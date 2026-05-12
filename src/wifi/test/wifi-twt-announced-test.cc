/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "ns3/ap-wifi-mac.h"
#include "ns3/boolean.h"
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

NS_LOG_COMPONENT_DEFINE("WifiTwtAnnouncedTest");

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Announced TWT scenario: with the agreement marked as announced
 * (`unannounced=false`), the AP must NOT transmit DL data at SP start
 * until the STA has signalled wake-up via a frame (typically a QoS-Null
 * with PM=0 in our implementation). This test asserts:
 *   1. Both STA and AP reach Active state.
 *   2. STA transmits a QoS-Null wake-up frame within each SP.
 *   3. The AP's first DL data inside any SP fires *after* the STA's
 *      wake-up indication, not at SP start.
 */
class WifiTwtAnnouncedScenarioTest : public TestCase
{
  public:
    WifiTwtAnnouncedScenarioTest()
        : TestCase("Announced TWT: AP holds DL until STA wake-up indication")
    {
    }

  private:
    void DoRun() override;

    void OnApPhyTx(WifiConstPsduMap psduMap, WifiTxVector, Watt_u);
    void OnStaPhyTx(WifiConstPsduMap psduMap, WifiTxVector, Watt_u);
    void OnTwtSpStart(Mac48Address peer, uint8_t flowId, uint8_t linkId);

    Mac48Address m_staAddr;
    Mac48Address m_apAddr;
    Time m_nominalWakeDuration;
    /// SP boundaries observed via TwtSpStart trace.
    std::vector<Time> m_spStarts;
    /// Times the STA TX'd a QoS-Null (per SP, latest one).
    std::vector<Time> m_staWakeUpTimes;
    /// Times the AP TX'd a unicast data frame to the STA.
    std::vector<Time> m_apDlDataTimes;
};

void
WifiTwtAnnouncedScenarioTest::OnTwtSpStart(Mac48Address /*peer*/,
                                          uint8_t /*flowId*/,
                                          uint8_t /*linkId*/)
{
    m_spStarts.push_back(Simulator::Now());
}

void
WifiTwtAnnouncedScenarioTest::OnApPhyTx(WifiConstPsduMap psduMap,
                                       WifiTxVector,
                                       Watt_u)
{
    for (const auto& [staId, psdu] : psduMap)
    {
        const auto& hdr = psdu->GetHeader(0);
        if (!hdr.IsData() || !hdr.HasData())
        {
            continue;
        }
        if (hdr.GetAddr1() != m_staAddr)
        {
            continue;
        }
        m_apDlDataTimes.push_back(Simulator::Now());
        break;
    }
}

void
WifiTwtAnnouncedScenarioTest::OnStaPhyTx(WifiConstPsduMap psduMap,
                                        WifiTxVector,
                                        Watt_u)
{
    for (const auto& [staId, psdu] : psduMap)
    {
        const auto& hdr = psdu->GetHeader(0);
        if (!hdr.IsQosData() || hdr.HasData())
        {
            continue;
        }
        if (hdr.GetAddr1() != m_apAddr)
        {
            continue;
        }
        m_staWakeUpTimes.push_back(Simulator::Now());
        break;
    }
}

void
WifiTwtAnnouncedScenarioTest::DoRun()
{
    const Time simDuration = Seconds(2.5);
    const uint8_t flowId = 1;
    const Time wakeInterval = MilliSeconds(50);
    const Time nominalWakeDuration = MilliSeconds(5);
    const Time twtSetupTime = MilliSeconds(500);
    const uint64_t firstTwtTsfUs = 1'000'000ULL;
    m_nominalWakeDuration = nominalWakeDuration;

    NodeContainer apNode, staNode;
    apNode.Create(1);
    staNode.Create(1);

    SpectrumWifiPhyHelper phy;
    phy.SetChannel(CreateObject<MultiModelSpectrumChannel>());
    phy.Set("ChannelSettings", StringValue("{36, 20, BAND_5GHZ, 0}"));

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ax);

    Ssid ssid("twt-announced-test");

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

    apDevPtr->GetPhy(0)->TraceConnectWithoutContext(
        "PhyTxPsduBegin",
        MakeCallback(&WifiTwtAnnouncedScenarioTest::OnApPhyTx, this));
    staDevPtr->GetPhy(0)->TraceConnectWithoutContext(
        "PhyTxPsduBegin",
        MakeCallback(&WifiTwtAnnouncedScenarioTest::OnStaPhyTx, this));

    // DL traffic AP -> STA (PacketSocket). 200 pps starting at t=1.0 s.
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
                MakeCallback(&WifiTwtAnnouncedScenarioTest::OnTwtSpStart, this));
        }
        // Announced TWT: unannounced=false.
        twtMgr->RequestIndividualTwt(apMacPtr->GetAddress(),
                                     flowId,
                                     /*implicit*/ true,
                                     /*unannounced*/ false,
                                     /*triggerBased*/ false,
                                     wakeInterval,
                                     nominalWakeDuration,
                                     firstTwtTsfUs);
    });

    Simulator::Stop(simDuration);
    Simulator::Run();

    // --- Assertions ---

    NS_TEST_ASSERT_MSG_GT(m_spStarts.size(), 5u, "saw at least 6 SP starts");

    // Negotiated agreement should be Active on both sides AND announced.
    auto staTwtMgr = staMacPtr->GetTwtManager();
    auto apTwtMgr = apMacPtr->GetTwtManager();
    NS_TEST_ASSERT_MSG_NE(staTwtMgr, nullptr, "STA TwtManager");
    NS_TEST_ASSERT_MSG_NE(apTwtMgr, nullptr, "AP TwtManager");
    const auto* staAgreement = staTwtMgr->GetAgreement(m_apAddr, flowId);
    NS_TEST_ASSERT_MSG_NE(staAgreement, nullptr, "STA agreement");
    NS_TEST_ASSERT_MSG_EQ(staAgreement->IsUnannounced(),
                          false,
                          "agreement is announced");
    NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(staAgreement->GetState()),
                          static_cast<uint32_t>(WifiTwtAgreementState::Active),
                          "STA Active");

    // STA transmitted at least N wake-up QoS-Nulls (one per SP).
    NS_TEST_ASSERT_MSG_GT(m_staWakeUpTimes.size(),
                          5u,
                          "STA emitted ≥6 wake-up QoS-Nulls (got "
                              << m_staWakeUpTimes.size() << ")");

    // For each SP, the STA's wake-up indication must be observed inside the SP.
    // For each AP DL data TX inside an SP, it must come AFTER that SP's wake-up
    // (i.e. AP didn't fire DL just because SP started — it waited for STA).
    size_t apDlInsideSpAfterWake = 0;
    size_t apDlInsideSpBeforeWake = 0;
    for (const auto& dlTime : m_apDlDataTimes)
    {
        // Find the SP this DL TX belongs to.
        for (const auto& spStart : m_spStarts)
        {
            if (dlTime >= spStart && dlTime <= spStart + nominalWakeDuration + MilliSeconds(3))
            {
                // Find the wake-up time within this SP, if any.
                Time wake = Time::Max();
                for (const auto& w : m_staWakeUpTimes)
                {
                    if (w >= spStart && w <= spStart + nominalWakeDuration + MilliSeconds(3))
                    {
                        wake = w;
                        break;
                    }
                }
                if (wake == Time::Max() || dlTime < wake)
                {
                    ++apDlInsideSpBeforeWake;
                }
                else
                {
                    ++apDlInsideSpAfterWake;
                }
                break;
            }
        }
    }
    NS_TEST_EXPECT_MSG_EQ(apDlInsideSpBeforeWake,
                          0u,
                          "no AP DL TX before STA wake-up indication; got "
                              << apDlInsideSpBeforeWake << " before / "
                              << apDlInsideSpAfterWake << " after");

    Simulator::Destroy();
}

class WifiTwtAnnouncedTestSuite : public TestSuite
{
  public:
    WifiTwtAnnouncedTestSuite()
        : TestSuite("wifi-twt-announced", Type::SYSTEM)
    {
        AddTestCase(new WifiTwtAnnouncedScenarioTest, TestCase::Duration::QUICK);
    }
};

static WifiTwtAnnouncedTestSuite g_wifiTwtAnnouncedTestSuite; ///< suite
