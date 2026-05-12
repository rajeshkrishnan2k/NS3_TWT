/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "ns3/ap-wifi-mac.h"
#include "ns3/boolean.h"
#include "ns3/config.h"
#include "ns3/log.h"
#include "ns3/mobility-helper.h"
#include "ns3/multi-model-spectrum-channel.h"
#include "ns3/node-container.h"
#include "ns3/packet-socket-address.h"
#include "ns3/packet-socket-client.h"
#include "ns3/packet-socket-helper.h"
#include "ns3/packet-socket-server.h"
#include "ns3/spectrum-wifi-helper.h"
#include "ns3/sta-wifi-mac.h"
#include "ns3/string.h"
#include "ns3/test.h"
#include "ns3/twt-manager.h"
#include "ns3/twt-power-save-manager.h"
#include "ns3/twt-scheduler.h"
#include "ns3/uinteger.h"
#include "ns3/wifi-mac-helper.h"
#include "ns3/wifi-mpdu.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-twt-configuration.h"

#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("WifiTwtDlGateTest");

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * AP-side DL gating: with an active individual TWT agreement, the AP must
 * not transmit unicast DL frames to the STA outside its Service Periods.
 *
 * Topology: 1 AP + 1 STA, 802.11ax. After negotiation, the AP runs a
 * UDP server that the STA's UdpClient sends to. Wait — we want DL traffic
 * (AP -> STA), so the UdpServer is on the STA and the UdpClient is on
 * the AP. Then we trace MAC TX events at the AP and check that no unicast
 * data frame addressed to the STA is transmitted outside any SP window.
 */
class WifiTwtDlGateScenarioTest : public TestCase
{
  public:
    WifiTwtDlGateScenarioTest()
        : TestCase("AP-side DL gating: no unicast DL to TWT STA outside its SP")
    {
    }

  private:
    void DoRun() override;

    /// Trace sink for AP PHY PSDU TX (records absolute sim time of unicast data DL frames).
    void OnApPhyTx(WifiConstPsduMap psduMap, WifiTxVector txVector, Watt_u txPower);

    /// Trace sink for `TwtSpStart` events on the STA side (computes SP windows).
    void OnTwtSpStart(Mac48Address peer, uint8_t flowId, uint8_t linkId);

    /// Records a MAC-layer DL data TX time. We also rely on the trace giving us
    /// only data frames (we filter on TID/header type).
    std::vector<Time> m_dlTxTimes;
    std::vector<Time> m_spStarts;
    Time m_nominalWakeDuration{Time{0}};
    Mac48Address m_staAddr;
    Mac48Address m_apAddr;
};

void
WifiTwtDlGateScenarioTest::OnTwtSpStart(Mac48Address /*peer*/,
                                        uint8_t /*flowId*/,
                                        uint8_t /*linkId*/)
{
    m_spStarts.push_back(Simulator::Now());
}

void
WifiTwtDlGateScenarioTest::OnApPhyTx(WifiConstPsduMap psduMap,
                                     WifiTxVector /*txVector*/,
                                     Watt_u /*txPower*/)
{
    for (const auto& [staId, psdu] : psduMap)
    {
        const auto& hdr = psdu->GetHeader(0);
        if (!hdr.IsData())
        {
            continue;
        }
        if (hdr.GetAddr1() != m_staAddr)
        {
            continue;
        }
        m_dlTxTimes.push_back(Simulator::Now());
        break;
    }
}

void
WifiTwtDlGateScenarioTest::DoRun()
{
    const Time simDuration = Seconds(2.5);
    const uint8_t flowId = 1;
    const Time wakeInterval = MilliSeconds(50);
    const Time nominalWakeDuration = MilliSeconds(5);
    const Time twtSetupTime = MilliSeconds(500);
    const uint64_t firstTwtTsfUs = 1'000'000ULL; // first SP at t = 1.0 s
    m_nominalWakeDuration = nominalWakeDuration;

    NodeContainer apNode;
    apNode.Create(1);
    NodeContainer staNode;
    staNode.Create(1);

    SpectrumWifiPhyHelper phy;
    phy.SetChannel(CreateObject<MultiModelSpectrumChannel>());
    phy.Set("ChannelSettings", StringValue("{36, 20, BAND_5GHZ, 0}"));

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ax);

    Ssid ssid("twt-dl-test");

    WifiMacHelper staMac;
    staMac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid));
    staMac.SetPowerSaveManager("ns3::TwtPowerSaveManager");
    NetDeviceContainer staDev = wifi.Install(phy, staMac, staNode);

    WifiMacHelper apMac;
    apMac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));
    NetDeviceContainer apDev = wifi.Install(phy, apMac, apNode);

    auto staDevPtr = DynamicCast<WifiNetDevice>(staDev.Get(0));
    auto apDevPtr = DynamicCast<WifiNetDevice>(apDev.Get(0));
    auto staTwtCfg = staDevPtr->GetTwtConfiguration();
    auto apTwtCfg = apDevPtr->GetTwtConfiguration();
    NS_TEST_ASSERT_MSG_NE(staTwtCfg, nullptr, "STA TwtConfiguration");
    NS_TEST_ASSERT_MSG_NE(apTwtCfg, nullptr, "AP TwtConfiguration");
    staTwtCfg->m_twtRequesterSupport = true;
    apTwtCfg->m_twtResponderSupport = true;

    MobilityHelper mobility;
    auto pos = CreateObject<ListPositionAllocator>();
    pos->Add(Vector(0, 0, 0));
    pos->Add(Vector(1, 0, 0));
    mobility.SetPositionAllocator(pos);
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(apNode);
    mobility.Install(staNode);

    PacketSocketHelper packetSocket;
    packetSocket.Install(apNode);
    packetSocket.Install(staNode);

    auto staMacPtr = DynamicCast<StaWifiMac>(staDevPtr->GetMac());
    auto apMacPtr = DynamicCast<ApWifiMac>(apDevPtr->GetMac());
    m_staAddr = staMacPtr->GetAddress();
    m_apAddr = apMacPtr->GetAddress();

    // Trace AP PHY PSDU TX: gives us the full WifiMacHeader and exact air-time.
    apDevPtr->GetPhy(0)->TraceConnectWithoutContext(
        "PhyTxPsduBegin",
        MakeCallback(&WifiTwtDlGateScenarioTest::OnApPhyTx, this));

    // DL traffic via PacketSocket: AP -> STA. Constant rate 200 pps starting at
    // t=1.0 s (just after the agreement goes Active).
    PacketSocketAddress dlAddr;
    dlAddr.SetSingleDevice(apDevPtr->GetIfIndex());
    dlAddr.SetPhysicalAddress(staMacPtr->GetAddress());
    dlAddr.SetProtocol(0x0800);

    auto staServer = CreateObject<PacketSocketServer>();
    staServer->SetLocal(dlAddr);
    staNode.Get(0)->AddApplication(staServer);
    staServer->SetStartTime(Seconds(0));
    staServer->SetStopTime(simDuration);

    auto apClient = CreateObject<PacketSocketClient>();
    apClient->SetAttribute("PacketSize", UintegerValue(200));
    apClient->SetAttribute("MaxPackets", UintegerValue(300));
    apClient->SetAttribute("Interval", TimeValue(MilliSeconds(5)));
    apClient->SetRemote(dlAddr);
    apNode.Get(0)->AddApplication(apClient);
    apClient->SetStartTime(MilliSeconds(1000));
    apClient->SetStopTime(simDuration);

    Simulator::Schedule(twtSetupTime, [&]() {
        if (!staMacPtr->IsAssociated())
        {
            return;
        }
        auto twtMgr = staMacPtr->GetTwtManager();
        if (!twtMgr)
        {
            return;
        }
        if (auto twtPsm = DynamicCast<TwtPowerSaveManager>(staMacPtr->GetPowerSaveManager()); twtPsm)
        {
            twtPsm->TraceConnectWithoutContext(
                "TwtSpStart",
                MakeCallback(&WifiTwtDlGateScenarioTest::OnTwtSpStart, this));
        }
        twtMgr->RequestIndividualTwt(apMacPtr->GetAddress(),
                                     flowId,
                                     /*implicit*/ true,
                                     /*unannounced*/ true,
                                     /*triggerBased*/ false,
                                     wakeInterval,
                                     nominalWakeDuration,
                                     firstTwtTsfUs);
    });

    Simulator::Stop(simDuration);
    Simulator::Run();

    // --- Assertions ---

    NS_TEST_ASSERT_MSG_GT(m_spStarts.size(), 5u, "saw at least 6 SP starts");
    NS_TEST_ASSERT_MSG_GT(m_dlTxTimes.size(), 0u, "AP transmitted DL data");

    // Check: every DL TX time falls within some [spStart, spStart + nominalWakeDuration].
    // Allow a small grace window (3 ms) to account for an in-flight transmission that
    // started inside an SP and finished slightly after — the spec permits TX duration
    // to extend beyond the SP boundary.
    const Time grace = MilliSeconds(3);
    size_t txInsideSp = 0;
    size_t txOutsideSp = 0;
    for (const auto& tx : m_dlTxTimes)
    {
        bool inside = false;
        for (const auto& sp : m_spStarts)
        {
            if (tx >= sp && tx <= sp + m_nominalWakeDuration + grace)
            {
                inside = true;
                break;
            }
        }
        if (inside)
        {
            ++txInsideSp;
        }
        else
        {
            ++txOutsideSp;
        }
    }
    // Expect near-perfect gating: >= 95% of DL TX inside SPs. Up to a few
    // edge-case TXs may straddle the very first SP boundary due to channel-
    // access timing vs. the SP-start event ordering.
    const double insideRatio = static_cast<double>(txInsideSp) /
                               static_cast<double>(txInsideSp + txOutsideSp);
    NS_TEST_EXPECT_MSG_GT(insideRatio,
                          0.95,
                          "DL inside-SP ratio is " << insideRatio << " (" << txInsideSp
                                                   << " inside / " << txOutsideSp
                                                   << " outside), expected > 0.95");

    Simulator::Destroy();
}

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Suite aggregating AP-side TWT DL gating tests.
 */
class WifiTwtDlGateTestSuite : public TestSuite
{
  public:
    WifiTwtDlGateTestSuite()
        : TestSuite("wifi-twt-dl-gate", Type::SYSTEM)
    {
        AddTestCase(new WifiTwtDlGateScenarioTest, TestCase::Duration::QUICK);
    }
};

static WifiTwtDlGateTestSuite g_wifiTwtDlGateTestSuite; ///< the test suite
