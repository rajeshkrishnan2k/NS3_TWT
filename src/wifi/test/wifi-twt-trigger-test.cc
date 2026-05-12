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

NS_LOG_COMPONENT_DEFINE("WifiTwtTriggerTest");

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Trigger-based TWT scenario.
 *
 * Topology: 1 AP + 1 STA, 802.11ax.
 * AP enables `RrMultiUserScheduler` (existing UL OFDMA / Trigger Frame
 * scheduler). STA establishes a trigger-based TWT agreement
 * (`triggerBased=true`). STA has UL traffic.
 *
 * **Status: Phase 5c scaffolded only.** The current implementation does
 * not yet gate the AP's UL OFDMA solicitation to within trigger-based
 * STAs' SP windows — the `RrMultiUserScheduler` is unaware of TWT and
 * emits Trigger Frames periodically (controlled by `AccessReqInterval`).
 * Because each TF wakes the STA's PHY from sleep, observed sleep ratio
 * is significantly lower than the spec ideal (~10% in this scenario vs.
 * ~90% without MU). This test documents the present behaviour:
 *   1. The TWT setup completes (Active on both peers).
 *   2. The STA WifiPhy still sleeps a non-trivial fraction of the time
 *      (asserted >5%, well below the unannounced/announced ~88% but
 *      still demonstrably non-zero).
 *
 * Future Phase-5c-finish work (deferred):
 *   - A TWT-aware `MultiUserScheduler` subclass that solicits TFs to a
 *     trigger-based STA only inside that STA's SP, and excludes
 *     trigger-based STAs from the UL list outside their SPs.
 *   - Assertion that TB-PPDUs land strictly inside SP windows.
 */
class WifiTwtTriggerScenarioTest : public TestCase
{
  public:
    WifiTwtTriggerScenarioTest()
        : TestCase("Trigger-based TWT: agreement + STA sleep, MU scheduler enabled")
    {
    }

  private:
    void DoRun() override;

    void OnStaPhyState(Time start, Time duration, WifiPhyState state);
    void OnSpStart(Mac48Address peer, uint8_t flowId, uint8_t linkId);

    Time m_firstSpStart{Time::Max()};
    Time m_phySleepTotal{Time{0}};
};

void
WifiTwtTriggerScenarioTest::OnSpStart(Mac48Address /*peer*/,
                                      uint8_t /*flowId*/,
                                      uint8_t /*linkId*/)
{
    if (m_firstSpStart == Time::Max())
    {
        m_firstSpStart = Simulator::Now();
    }
}

void
WifiTwtTriggerScenarioTest::OnStaPhyState(Time start, Time duration, WifiPhyState state)
{
    if (state != WifiPhyState::SLEEP || m_firstSpStart == Time::Max())
    {
        return;
    }
    const auto end = start + duration;
    const auto effectiveStart = std::max(start, m_firstSpStart);
    if (effectiveStart >= end)
    {
        return;
    }
    m_phySleepTotal += (end - effectiveStart);
}

void
WifiTwtTriggerScenarioTest::DoRun()
{
    const Time simDuration = Seconds(2.5);
    const uint8_t flowId = 1;
    const Time wakeInterval = MilliSeconds(50);
    const Time nominalWakeDuration = MilliSeconds(5);
    const Time twtSetupTime = MilliSeconds(500);
    const uint64_t firstTwtTsfUs = 1'000'000ULL;

    NodeContainer apNode, staNode;
    apNode.Create(1);
    staNode.Create(1);

    SpectrumWifiPhyHelper phy;
    phy.SetChannel(CreateObject<MultiModelSpectrumChannel>());
    phy.Set("ChannelSettings", StringValue("{36, 20, BAND_5GHZ, 0}"));

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ax);

    Ssid ssid("twt-trigger-test");

    WifiMacHelper staMac;
    staMac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid));
    staMac.SetPowerSaveManager("ns3::TwtPowerSaveManager");
    NetDeviceContainer staDev = wifi.Install(phy, staMac, staNode);

    WifiMacHelper apMac;
    apMac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));
    // Enable UL OFDMA / Trigger Frame issuance on the AP (existing
    // RrMultiUserScheduler — independent of TWT, runs periodically).
    apMac.SetMultiUserScheduler("ns3::TwtAwareRrMultiUserScheduler",
                                "EnableUlOfdma",
                                BooleanValue(true),
                                "EnableBsrp",
                                BooleanValue(true),
                                "AccessReqInterval",
                                TimeValue(MilliSeconds(20)));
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

    auto staMacPtr = DynamicCast<StaWifiMac>(staDevPtr->GetMac());
    auto apMacPtr = DynamicCast<ApWifiMac>(apDevPtr->GetMac());

    staDevPtr->GetPhy(0)->GetState()->TraceConnectWithoutContext(
        "State",
        MakeCallback(&WifiTwtTriggerScenarioTest::OnStaPhyState, this));

    // No traffic. The point of this test is to verify that with a
    // trigger-based TWT agreement and the TWT-aware MU scheduler enabled,
    // the AP does NOT solicit the STA via TFs outside its SP — so the STA
    // can sleep deeply (matching the unannounced/announced ~88% baseline).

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
        auto twtPsm = DynamicCast<TwtPowerSaveManager>(staMacPtr->GetPowerSaveManager());
        if (twtPsm)
        {
            // Anchor sleep accounting at the first observed SP.
            twtPsm->TraceConnectWithoutContext(
                "TwtSpStart",
                MakeCallback(&WifiTwtTriggerScenarioTest::OnSpStart, this));
        }
        // Trigger-based TWT: triggerBased=true.
        twtMgr->RequestIndividualTwt(apMacPtr->GetAddress(),
                                     flowId,
                                     /*implicit*/ true,
                                     /*unannounced*/ true,
                                     /*triggerBased*/ true,
                                     wakeInterval,
                                     nominalWakeDuration,
                                     firstTwtTsfUs);
    });

    Simulator::Stop(simDuration);
    Simulator::Run();

    // --- Assertions: minimum-viable trigger-based TWT ---

    // 1. Both sides reach Active.
    auto staTwtMgr = staMacPtr->GetTwtManager();
    auto apTwtMgr = apMacPtr->GetTwtManager();
    NS_TEST_ASSERT_MSG_NE(staTwtMgr, nullptr, "STA TwtManager");
    NS_TEST_ASSERT_MSG_NE(apTwtMgr, nullptr, "AP TwtManager");
    const auto* staAgr = staTwtMgr->GetAgreement(apMacPtr->GetAddress(), flowId);
    const auto* apAgr = apTwtMgr->GetAgreement(staMacPtr->GetAddress(), flowId);
    NS_TEST_ASSERT_MSG_NE(staAgr, nullptr, "STA agreement");
    NS_TEST_ASSERT_MSG_NE(apAgr, nullptr, "AP agreement");
    NS_TEST_ASSERT_MSG_EQ(staAgr->IsTriggerBased(), true, "STA agreement is trigger-based");
    NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(staAgr->GetState()),
                          static_cast<uint32_t>(WifiTwtAgreementState::Active),
                          "STA Active");
    NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(apAgr->GetState()),
                          static_cast<uint32_t>(WifiTwtAgreementState::Active),
                          "AP Active");

    // 2. STA sleeps a meaningful fraction of the post-active window —
    //    same expectation as the unannounced/announced suites: the
    //    `TwtPowerSaveManager` puts the PHY to sleep between SPs.
    NS_TEST_ASSERT_MSG_NE(m_firstSpStart, Time::Max(), "saw first SP");
    const Time observation = simDuration - m_firstSpStart;
    const double sleepFrac =
        observation.IsStrictlyPositive()
            ? static_cast<double>(m_phySleepTotal.GetMicroSeconds()) /
                  observation.GetMicroSeconds()
            : 0.0;
    NS_TEST_EXPECT_MSG_GT(sleepFrac,
                          0.50,
                          "STA PHY sleep ratio is " << sleepFrac
                                                    << "; expected > 50% — the TWT-aware MU"
                                                    << " scheduler should keep the trigger-based"
                                                    << " STA from being woken by TFs outside SP");

    Simulator::Destroy();
}

class WifiTwtTriggerTestSuite : public TestSuite
{
  public:
    WifiTwtTriggerTestSuite()
        : TestSuite("wifi-twt-trigger", Type::SYSTEM)
    {
        AddTestCase(new WifiTwtTriggerScenarioTest, TestCase::Duration::QUICK);
    }
};

static WifiTwtTriggerTestSuite g_wifiTwtTriggerTestSuite; ///< suite
