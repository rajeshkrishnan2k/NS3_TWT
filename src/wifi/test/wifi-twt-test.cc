/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "ns3/buffer.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include "ns3/test.h"
#include "ns3/twt-action-frames.h"
#include "ns3/twt-element.h"
#include "ns3/twt-manager.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("WifiTwtTest");

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Round-trip serialization of the TWT element for an individual,
 * unannounced, implicit, non-trigger-based agreement.
 */
class WifiTwtElementRoundTripTest : public TestCase
{
  public:
    WifiTwtElementRoundTripTest()
        : TestCase("TWT element individual TWT serialization round trip")
    {
    }

  private:
    void DoRun() override
    {
        TwtElement orig;
        orig.m_control.negotiationType = WifiTwtNegotiationType::IndividualTwt;
        orig.m_control.responderPmMode = false;
        orig.m_control.infoFrameDisabled = true;
        orig.m_control.wakeDurationUnitIs1024Us = false;

        TwtElement::IndividualParams p;
        p.requester = true;
        p.command = WifiTwtSetupCommand::Request;
        p.triggerBased = false;
        p.implicit = true;
        p.unannounced = true;
        p.flowId = 3;
        p.wakeIntervalExponent = 10;
        p.protection = false;
        p.targetWakeTime = 0x0123456789abcdefULL;
        p.nominalMinWakeDuration = 5;
        p.wakeIntervalMantissa = 0xbeef;
        p.twtChannel = 0;
        orig.m_individualParams = p;

        const auto sz = orig.GetSerializedSize();
        NS_TEST_ASSERT_MSG_EQ(sz, 17u, "Header(2) + body(15) = 17");

        Buffer buf;
        buf.AddAtStart(sz);
        orig.Serialize(buf.Begin());

        TwtElement decoded;
        decoded.Deserialize(buf.Begin());

        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(decoded.m_control.negotiationType),
                              static_cast<uint32_t>(WifiTwtNegotiationType::IndividualTwt),
                              "negotiation type");
        NS_TEST_ASSERT_MSG_EQ(decoded.m_control.infoFrameDisabled, true, "info frame disabled");
        NS_TEST_ASSERT_MSG_EQ(decoded.m_individualParams.has_value(), true, "params present");
        const auto& d = *decoded.m_individualParams;
        NS_TEST_ASSERT_MSG_EQ(d.flowId, 3, "flow id");
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(d.command),
                              static_cast<uint32_t>(WifiTwtSetupCommand::Request),
                              "setup command");
        NS_TEST_ASSERT_MSG_EQ(d.implicit, true, "implicit");
        NS_TEST_ASSERT_MSG_EQ(d.unannounced, true, "unannounced");
        NS_TEST_ASSERT_MSG_EQ(d.requester, true, "requester");
        NS_TEST_ASSERT_MSG_EQ(d.wakeIntervalExponent, 10, "exponent");
        NS_TEST_ASSERT_MSG_EQ(d.wakeIntervalMantissa, 0xbeef, "mantissa");
        NS_TEST_ASSERT_MSG_EQ(d.targetWakeTime, 0x0123456789abcdefULL, "TWT");
        NS_TEST_ASSERT_MSG_EQ(d.nominalMinWakeDuration, 5, "wake duration units");
    }
};

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Round-trip of the TWT Setup, Teardown, and Information Action frame bodies.
 */
class WifiTwtActionFrameRoundTripTest : public TestCase
{
  public:
    WifiTwtActionFrameRoundTripTest()
        : TestCase("TWT action frame body serialization round trip")
    {
    }

  private:
    void DoRun() override
    {
        // --- Setup ---
        {
            TwtSetupHeader hdr;
            hdr.m_dialogToken = 42;
            hdr.m_twt.m_control.negotiationType = WifiTwtNegotiationType::IndividualTwt;
            TwtElement::IndividualParams p;
            p.flowId = 5;
            p.command = WifiTwtSetupCommand::Accept;
            p.requester = false;
            p.implicit = true;
            p.unannounced = true;
            p.wakeIntervalExponent = 10;
            p.wakeIntervalMantissa = 1024;
            p.targetWakeTime = 0xdeadbeefULL;
            p.nominalMinWakeDuration = 3;
            hdr.m_twt.m_individualParams = p;

            Buffer buf;
            buf.AddAtStart(hdr.GetSerializedSize());
            hdr.Serialize(buf.Begin());
            TwtSetupHeader dec;
            dec.Deserialize(buf.Begin());
            NS_TEST_ASSERT_MSG_EQ(dec.m_dialogToken, 42, "dialog token");
            NS_TEST_ASSERT_MSG_EQ(dec.m_twt.m_individualParams->flowId, 5, "flow id");
            NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(dec.m_twt.m_individualParams->command),
                                  static_cast<uint32_t>(WifiTwtSetupCommand::Accept),
                                  "setup command");
        }
        // --- Teardown ---
        {
            TwtTeardownHeader hdr;
            hdr.m_flowId = 6;
            hdr.m_allTwt = true;
            Buffer buf;
            buf.AddAtStart(hdr.GetSerializedSize());
            hdr.Serialize(buf.Begin());
            TwtTeardownHeader dec;
            dec.Deserialize(buf.Begin());
            NS_TEST_ASSERT_MSG_EQ(dec.m_flowId, 6, "flow id");
            NS_TEST_ASSERT_MSG_EQ(dec.m_allTwt, true, "all twt");
        }
        // --- Information ---
        {
            TwtInformationHeader hdr;
            hdr.m_flowId = 1;
            hdr.m_responseRequested = false;
            hdr.m_nextTwtRequest = true;
            hdr.m_nextTwtSubfieldSize = 3;
            hdr.m_nextTwt = 0x1122334455667788ULL;
            Buffer buf;
            buf.AddAtStart(hdr.GetSerializedSize());
            hdr.Serialize(buf.Begin());
            TwtInformationHeader dec;
            dec.Deserialize(buf.Begin());
            NS_TEST_ASSERT_MSG_EQ(dec.m_flowId, 1, "flow id");
            NS_TEST_ASSERT_MSG_EQ(dec.m_nextTwtRequest, true, "next twt request");
            NS_TEST_ASSERT_MSG_EQ(dec.m_nextTwtSubfieldSize, 3, "next twt size");
            NS_TEST_ASSERT_MSG_EQ(dec.m_nextTwt, 0x1122334455667788ULL, "next twt");
        }
    }
};

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * State machine: requester -> SetupSent -> Active on Accept; suspend/resume
 * via Information; teardown.
 */
class WifiTwtManagerStateMachineTest : public TestCase
{
  public:
    WifiTwtManagerStateMachineTest()
        : TestCase("TwtManager state machine transitions")
    {
    }

  private:
    void DoRun() override
    {
        const Mac48Address ap("00:00:00:00:00:01");
        const Mac48Address sta("00:00:00:00:00:02");

        // --- STA-side requester ---
        Ptr<TwtManager> staMgr = CreateObject<TwtManager>();
        staMgr->SetIsAp(false);
        bool setupSent = false;
        TwtSetupHeader sentByStaMgr;
        staMgr->SetSetupTxCallback(
            [&](Mac48Address /*to*/, TwtSetupHeader hdr) {
                setupSent = true;
                sentByStaMgr = hdr;
            });

        staMgr->RequestIndividualTwt(ap,
                                     /*flowId*/ 2,
                                     /*implicit*/ true,
                                     /*unannounced*/ true,
                                     /*triggerBased*/ false,
                                     /*wakeInterval*/ MilliSeconds(20),
                                     /*nominalWakeDuration*/ MicroSeconds(512),
                                     /*targetWakeTime*/ 1'000'000ULL);
        NS_TEST_ASSERT_MSG_EQ(setupSent, true, "STA emitted Setup body");
        const auto* a = staMgr->GetAgreement(ap, 2);
        NS_TEST_ASSERT_MSG_NE(a, nullptr, "agreement created");
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(a->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::SetupSent),
                              "STA in SetupSent");

        // --- AP-side responder receives the request ---
        Ptr<TwtManager> apMgr = CreateObject<TwtManager>();
        apMgr->SetIsAp(true);
        TwtSetupHeader sentByApMgr;
        apMgr->SetSetupTxCallback(
            [&](Mac48Address /*to*/, TwtSetupHeader hdr) { sentByApMgr = hdr; });
        apMgr->OnTwtSetupRx(sta, sentByStaMgr);
        const auto* apAgreement = apMgr->GetAgreement(sta, 2);
        NS_TEST_ASSERT_MSG_NE(apAgreement, nullptr, "AP recorded agreement");
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(apAgreement->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "AP in Active after Accept");
        NS_TEST_ASSERT_MSG_EQ(
            static_cast<uint32_t>(sentByApMgr.m_twt.m_individualParams->command),
            static_cast<uint32_t>(WifiTwtSetupCommand::Accept),
            "AP responded with Accept");

        // --- STA receives the Accept ---
        staMgr->OnTwtSetupRx(ap, sentByApMgr);
        a = staMgr->GetAgreement(ap, 2);
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(a->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "STA in Active after receiving Accept");

        // --- Suspend via Information frame ---
        TwtInformationHeader info;
        info.m_flowId = 2;
        info.m_nextTwtSubfieldSize = 3;
        info.m_nextTwt = 5'000'000ULL;
        staMgr->OnTwtInformationRx(ap, info);
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(staMgr->GetAgreement(ap, 2)->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Suspended),
                              "STA in Suspended");

        // --- Resume ---
        info.m_nextTwt = 0;
        info.m_nextTwtSubfieldSize = 0;
        staMgr->OnTwtInformationRx(ap, info);
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(staMgr->GetAgreement(ap, 2)->GetState()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "STA back in Active");

        // --- Teardown from STA side ---
        staMgr->TeardownIndividualTwt(ap, 2);
        NS_TEST_ASSERT_MSG_EQ(staMgr->GetAgreement(ap, 2),
                              nullptr,
                              "agreement removed after teardown");
    }
};

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Round-trip serialization of the TWT element for a broadcast TWT.
 */
class WifiTwtElementBroadcastRoundTripTest : public TestCase
{
  public:
    WifiTwtElementBroadcastRoundTripTest()
        : TestCase("TWT element broadcast TWT serialization round trip")
    {
    }

  private:
    void DoRun() override
    {
        TwtElement orig;
        orig.m_control.negotiationType = WifiTwtNegotiationType::BroadcastSched;
        orig.m_control.wakeDurationUnitIs1024Us = true;

        TwtElement::BroadcastParams b;
        b.requester = false;
        b.command = WifiTwtSetupCommand::Accept;
        b.triggerBased = true;
        b.lastBroadcastParamSet = true;
        b.unannounced = true;
        b.btwtRecommendation = 4;
        b.wakeIntervalExponent = 12;
        b.targetWakeTime = 0xfeedfacecafebabeULL;
        b.nominalMinWakeDuration = 9;
        b.wakeIntervalMantissa = 0xabcd;
        b.btwtId = 17;
        b.broadcastPersistence = 200;
        orig.m_broadcastParams = b;

        const auto sz = orig.GetSerializedSize();
        NS_TEST_ASSERT_MSG_EQ(sz, 18u, "Header(2) + body(16) = 18 for broadcast TWT");

        Buffer buf;
        buf.AddAtStart(sz);
        orig.Serialize(buf.Begin());

        TwtElement decoded;
        decoded.Deserialize(buf.Begin());

        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(decoded.m_control.negotiationType),
                              static_cast<uint32_t>(WifiTwtNegotiationType::BroadcastSched),
                              "negotiation type");
        NS_TEST_ASSERT_MSG_EQ(decoded.m_broadcastParams.has_value(), true, "broadcast params");
        const auto& d = *decoded.m_broadcastParams;
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(d.command),
                              static_cast<uint32_t>(WifiTwtSetupCommand::Accept),
                              "cmd");
        NS_TEST_ASSERT_MSG_EQ(d.triggerBased, true, "trigger");
        NS_TEST_ASSERT_MSG_EQ(d.lastBroadcastParamSet, true, "last bcast param set");
        NS_TEST_ASSERT_MSG_EQ(d.btwtRecommendation, 4, "rec");
        NS_TEST_ASSERT_MSG_EQ(d.wakeIntervalExponent, 12, "exp");
        NS_TEST_ASSERT_MSG_EQ(d.targetWakeTime, 0xfeedfacecafebabeULL, "twt");
        NS_TEST_ASSERT_MSG_EQ(d.wakeIntervalMantissa, 0xabcd, "mant");
        NS_TEST_ASSERT_MSG_EQ(d.btwtId, 17, "btwtId");
        NS_TEST_ASSERT_MSG_EQ(d.broadcastPersistence, 200, "persistence");
    }
};

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Verifies that TwtManager fires its agreement-change callback at the
 * expected transitions (Active on Accept, Suspended on Information with
 * NextTWT, Active on Information clearing NextTWT, TornDown on Teardown).
 */
class WifiTwtAgreementChangeCallbackTest : public TestCase
{
  public:
    WifiTwtAgreementChangeCallbackTest()
        : TestCase("TwtManager agreement-change callback fires at transitions")
    {
    }

  private:
    void DoRun() override
    {
        const Mac48Address ap("00:00:00:00:00:01");
        const Mac48Address sta("00:00:00:00:00:02");

        Ptr<TwtManager> staMgr = CreateObject<TwtManager>();
        staMgr->SetIsAp(false);
        TwtSetupHeader sentSetup;
        staMgr->SetSetupTxCallback(
            [&](Mac48Address, TwtSetupHeader hdr) { sentSetup = hdr; });

        std::vector<WifiTwtAgreementState> notifiedStates;
        staMgr->SetAgreementChangeCallback(
            [&](const WifiTwtAgreement&, WifiTwtAgreementState s) {
                notifiedStates.push_back(s);
            });

        staMgr->RequestIndividualTwt(ap, 1, true, true, false,
                                     MilliSeconds(20), MicroSeconds(512), 1'000'000ULL);
        // STA Request: no transition fires (the callback fires on the responder side
        // when it receives the request, and on requester side when Accept arrives).
        NS_TEST_ASSERT_MSG_EQ(notifiedStates.size(), 0u, "no transition yet");

        // Synthesize an Accept response from AP.
        TwtSetupHeader accept = sentSetup;
        accept.m_twt.m_individualParams->command = WifiTwtSetupCommand::Accept;
        accept.m_twt.m_individualParams->requester = false;
        staMgr->OnTwtSetupRx(ap, accept);
        NS_TEST_ASSERT_MSG_EQ(notifiedStates.size(), 1u, "Active fired on Accept");
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(notifiedStates.back()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "first state Active");

        TwtInformationHeader info;
        info.m_flowId = 1;
        info.m_nextTwtSubfieldSize = 3;
        info.m_nextTwt = 5'000'000ULL;
        staMgr->OnTwtInformationRx(ap, info);
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(notifiedStates.back()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Suspended),
                              "Suspended fired on Information(NextTWT)");

        info.m_nextTwt = 0;
        info.m_nextTwtSubfieldSize = 0;
        staMgr->OnTwtInformationRx(ap, info);
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(notifiedStates.back()),
                              static_cast<uint32_t>(WifiTwtAgreementState::Active),
                              "Active fired on Information(resume)");

        staMgr->TeardownIndividualTwt(ap, 1);
        NS_TEST_ASSERT_MSG_EQ(static_cast<uint32_t>(notifiedStates.back()),
                              static_cast<uint32_t>(WifiTwtAgreementState::TornDown),
                              "TornDown fired on Teardown");
    }
};

/**
 * @ingroup wifi-test
 * @ingroup tests
 *
 * Aggregates the TWT unit tests.
 */
class WifiTwtTestSuite : public TestSuite
{
  public:
    WifiTwtTestSuite()
        : TestSuite("wifi-twt", Type::UNIT)
    {
        AddTestCase(new WifiTwtElementRoundTripTest, TestCase::Duration::QUICK);
        AddTestCase(new WifiTwtElementBroadcastRoundTripTest, TestCase::Duration::QUICK);
        AddTestCase(new WifiTwtActionFrameRoundTripTest, TestCase::Duration::QUICK);
        AddTestCase(new WifiTwtManagerStateMachineTest, TestCase::Duration::QUICK);
        AddTestCase(new WifiTwtAgreementChangeCallbackTest, TestCase::Duration::QUICK);
    }
};

static WifiTwtTestSuite g_wifiTwtTestSuite; ///< the test suite
