/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "ns3/ap-wifi-mac.h"
#include "ns3/boolean.h"
#include "ns3/constant-position-mobility-model.h"
#include "ns3/log.h"
#include "ns3/mobility-helper.h"
#include "ns3/multi-model-spectrum-channel.h"
#include "ns3/node-container.h"
#include "ns3/spectrum-wifi-helper.h"
#include "ns3/sta-wifi-mac.h"
#include "ns3/string.h"
#include "ns3/test.h"
#include "ns3/twt-manager.h"
#include "ns3/twt-power-save-manager.h"
#include "ns3/uinteger.h"
#include "ns3/wifi-mac-helper.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-twt-configuration.h"

#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("WifiTwtIntegrationTest");

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * End-to-end integration test for individual TWT.
 *
 * Topology: 1 AP + 1 STA, 802.11ax, 5 GHz, 20 MHz.
 *
 * AP advertises TWT responder support, STA advertises TWT requester support.
 * STA uses TwtPowerSaveManager. After association completes the STA issues
 * an individual, unannounced, non-trigger-based TWT Setup. The AP's TwtManager
 * auto-replies with Accept.
 *
 * Verifies:
 *   1. The full Action-frame negotiation completes — both STA and AP have
 *      an Active agreement.
 *   2. The STA fires `TwtSpStart` events on the agreed schedule
 *      (`targetWakeTime + n * wakeInterval`), within 2 ms tolerance.
 *   3. The STA's WifiPhy is in SLEEP for a meaningful fraction of the time
 *      after the first SP fires.
 */
class WifiTwtIndividualScenarioTest : public TestCase
{
  public:
    WifiTwtIndividualScenarioTest()
        : TestCase("End-to-end individual TWT negotiation, scheduling, and PHY sleep")
    {
    }

  private:
    void DoRun() override;

    /// Trace sink for STA WifiPhy state changes.
    void OnStaPhyStateChange(Time start, Time duration, WifiPhyState state);

    /// Trace sink for TwtSpStart events.
    void OnTwtSpStart(Mac48Address peer, uint8_t flowId, uint8_t linkId);

    Time m_phySleepTotal{Time{0}};      ///< total STA PHY sleep, post first SP
    Time m_firstSpStart{Time::Max()};   ///< sim time of first observed SP start
    std::vector<Time> m_spStartTimes;   ///< absolute sim times of `TwtSpStart`
};

void
WifiTwtIndividualScenarioTest::OnStaPhyStateChange(Time start, Time duration, WifiPhyState state)
{
    if (state != WifiPhyState::SLEEP)
    {
        return;
    }
    if (m_firstSpStart == Time::Max())
    {
        // First SP hasn't fired yet — sleep before that point isn't TWT-attributable.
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
WifiTwtIndividualScenarioTest::OnTwtSpStart(Mac48Address /*peer*/,
                                            uint8_t /*flowId*/,
                                            uint8_t /*linkId*/)
{
    const auto now = Simulator::Now();
    if (m_firstSpStart == Time::Max())
    {
        m_firstSpStart = now;
    }
    m_spStartTimes.push_back(now);
}

void
WifiTwtIndividualScenarioTest::DoRun()
{
    const Time simDuration = Seconds(2.5);
    const uint8_t flowId = 1;
    const Time wakeInterval = MilliSeconds(50);
    const Time nominalWakeDuration = MilliSeconds(5);
    const Time twtSetupTime = MilliSeconds(500);
    const uint64_t firstTwtTsfUs = 1'000'000ULL; // first SP at t = 1.0 s of sim time

    NodeContainer apNode;
    apNode.Create(1);
    NodeContainer staNode;
    staNode.Create(1);

    SpectrumWifiPhyHelper phy;
    phy.SetChannel(CreateObject<MultiModelSpectrumChannel>());
    phy.Set("ChannelSettings", StringValue("{36, 20, BAND_5GHZ, 0}"));

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ax);

    Ssid ssid("twt-test");

    // STA: TwtPowerSaveManager
    WifiMacHelper staMac;
    staMac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid));
    staMac.SetPowerSaveManager("ns3::TwtPowerSaveManager");
    NetDeviceContainer staDev = wifi.Install(phy, staMac, staNode);

    // AP
    WifiMacHelper apMac;
    apMac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));
    NetDeviceContainer apDev = wifi.Install(phy, apMac, apNode);

    auto staDevPtr = DynamicCast<WifiNetDevice>(staDev.Get(0));
    auto apDevPtr = DynamicCast<WifiNetDevice>(apDev.Get(0));
    auto staTwtCfg = staDevPtr->GetTwtConfiguration();
    auto apTwtCfg = apDevPtr->GetTwtConfiguration();
    NS_TEST_ASSERT_MSG_NE(staTwtCfg, nullptr, "STA TwtConfiguration must exist on ax STA");
    NS_TEST_ASSERT_MSG_NE(apTwtCfg, nullptr, "AP TwtConfiguration must exist on ax AP");
    staTwtCfg->m_twtRequesterSupport = true;
    apTwtCfg->m_twtResponderSupport = true;

    // Mobility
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

    // STA PHY-state trace — `State` lives on WifiPhyStateHelper, not WifiPhy.
    auto staPhy = staDevPtr->GetPhy(0);
    staPhy->GetState()->TraceConnectWithoutContext(
        "State",
        MakeCallback(&WifiTwtIndividualScenarioTest::OnStaPhyStateChange, this));

    // After association is in place, issue the TWT Setup request.
    Simulator::Schedule(twtSetupTime, [&]() {
        if (!staMacPtr->IsAssociated())
        {
            std::cerr << "[twt-test] STA not yet associated at "
                      << twtSetupTime.As(Time::MS) << ", skipping TWT request\n";
            return;
        }
        auto staTwtMgr = staMacPtr->GetTwtManager();
        if (!staTwtMgr)
        {
            std::cerr << "[twt-test] STA has no TwtManager, skipping\n";
            return;
        }
        if (auto twtPsm = DynamicCast<TwtPowerSaveManager>(staMacPtr->GetPowerSaveManager()); twtPsm)
        {
            twtPsm->TraceConnectWithoutContext(
                "TwtSpStart",
                MakeCallback(&WifiTwtIndividualScenarioTest::OnTwtSpStart, this));
        }
        staTwtMgr->RequestIndividualTwt(apMacPtr->GetAddress(),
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

    auto staTwtMgr = staMacPtr->GetTwtManager();
    auto apTwtMgr = apMacPtr->GetTwtManager();
    NS_TEST_ASSERT_MSG_NE(staTwtMgr, nullptr, "STA TwtManager exists");
    NS_TEST_ASSERT_MSG_NE(apTwtMgr, nullptr, "AP TwtManager exists");

    // 1. Full negotiation: both peers reach Active.
    const auto* staAgreement = staTwtMgr->GetAgreement(apMacPtr->GetAddress(), flowId);
    const auto* apAgreement = apTwtMgr->GetAgreement(staMacPtr->GetAddress(), flowId);
    NS_TEST_ASSERT_MSG_NE(staAgreement, nullptr, "STA-side agreement exists");
    NS_TEST_ASSERT_MSG_NE(apAgreement, nullptr, "AP-side agreement exists");
    if (staAgreement)
    {
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(staAgreement->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "STA agreement is Active");
    }
    if (apAgreement)
    {
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(apAgreement->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "AP agreement is Active");
    }

    // 2. SP starts on schedule. AP TSF == sim time, so the first SP should
    //    fire at firstTwtTsfUs of sim time.
    NS_TEST_ASSERT_MSG_GT(m_spStartTimes.size(),
                          5u,
                          "saw at least 6 SP starts (got " << m_spStartTimes.size() << ")");
    const Time firstExpected = MicroSeconds(firstTwtTsfUs);
    const Time tolerance = MilliSeconds(2);
    for (size_t i = 0; i < m_spStartTimes.size(); ++i)
    {
        const Time expected = firstExpected + i * wakeInterval;
        const Time delta = (m_spStartTimes[i] >= expected) ? (m_spStartTimes[i] - expected)
                                                            : (expected - m_spStartTimes[i]);
        NS_TEST_EXPECT_MSG_LT(delta,
                              tolerance,
                              "SP " << i << " fired at " << m_spStartTimes[i].As(Time::MS)
                                    << ", expected " << expected.As(Time::MS));
    }

    // 3. STA PHY sleep ratio after first SP.
    if (m_firstSpStart != Time::Max())
    {
        const Time observation = simDuration - m_firstSpStart;
        if (observation.GetMicroSeconds() > 0)
        {
            const double sleepRatio =
                static_cast<double>(m_phySleepTotal.GetMicroSeconds()) /
                static_cast<double>(observation.GetMicroSeconds());
            NS_TEST_EXPECT_MSG_GT(sleepRatio,
                                  0.30,
                                  "STA PHY sleep ratio after first SP is "
                                      << sleepRatio << ", expected > 0.30");
        }
    }
    else
    {
        NS_TEST_EXPECT_MSG_EQ(true, false, "no SP start observed");
    }

    Simulator::Destroy();
}

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Suite aggregating the TWT integration tests.
 */
class WifiTwtIntegrationTestSuite : public TestSuite
{
  public:
    WifiTwtIntegrationTestSuite()
        : TestSuite("wifi-twt-integration", Type::SYSTEM)
    {
        AddTestCase(new WifiTwtIndividualScenarioTest, TestCase::Duration::QUICK);
    }
};

static WifiTwtIntegrationTestSuite g_wifiTwtIntegrationTestSuite; ///< the test suite
