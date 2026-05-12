/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "twt-manager.h"

#include "ns3/log.h"
#include "ns3/simulator.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("TwtManager");
NS_OBJECT_ENSURE_REGISTERED(TwtManager);

TypeId
TwtManager::GetTypeId()
{
    static TypeId tid = TypeId("ns3::TwtManager")
                            .SetParent<Object>()
                            .SetGroupName("Wifi")
                            .AddConstructor<TwtManager>();
    return tid;
}

TwtManager::TwtManager() = default;
TwtManager::~TwtManager() = default;

void
TwtManager::DoDispose()
{
    m_agreements.clear();
    m_setupTxCb = nullptr;
    m_teardownTxCb = nullptr;
    m_informationTxCb = nullptr;
    m_agreementChangeCb = nullptr;
    Object::DoDispose();
}

void
TwtManager::SetSetupTxCallback(SetupTxCallback cb)
{
    m_setupTxCb = cb;
}

void
TwtManager::SetTeardownTxCallback(TeardownTxCallback cb)
{
    m_teardownTxCb = cb;
}

void
TwtManager::SetInformationTxCallback(InformationTxCallback cb)
{
    m_informationTxCb = cb;
}

void
TwtManager::SetAgreementChangeCallback(AgreementChangeCallback cb)
{
    m_agreementChangeCb = cb;
}

void
TwtManager::SetIsAp(bool thisIsAp)
{
    m_isAp = thisIsAp;
}

void
TwtManager::RequestIndividualTwt(Mac48Address peer,
                                 uint8_t flowId,
                                 bool implicit,
                                 bool unannounced,
                                 bool triggerBased,
                                 Time wakeInterval,
                                 Time nominalWakeDuration,
                                 uint64_t targetWakeTime)
{
    NS_LOG_FUNCTION(this << peer << +flowId);
    NS_ABORT_MSG_IF(m_isAp, "RequestIndividualTwt invoked on AP / responder");
    NS_ABORT_MSG_IF(flowId > 7, "TWT flow id out of range");

    const Key key{peer, flowId};
    WifiTwtAgreement agreement(flowId,
                               peer,
                               /*requestingNode*/ true,
                               implicit,
                               unannounced,
                               triggerBased,
                               wakeInterval,
                               nominalWakeDuration,
                               MicroSeconds(targetWakeTime));
    agreement.SetState(WifiTwtAgreementState::SetupSent);
    m_agreements[key] = agreement;

    TwtSetupHeader hdr;
    hdr.m_dialogToken = m_dialogTokenSeq++;
    hdr.m_twt.m_control.negotiationType = WifiTwtNegotiationType::IndividualTwt;
    TwtElement::IndividualParams p;
    p.requester = true;
    p.command = WifiTwtSetupCommand::Request;
    p.triggerBased = triggerBased;
    p.implicit = implicit;
    p.unannounced = unannounced;
    p.flowId = flowId;
    // Encode wake interval = mantissa * 2^exponent microseconds.
    const uint64_t wiUs = static_cast<uint64_t>(wakeInterval.GetMicroSeconds());
    uint8_t expo = 0;
    uint64_t mant = wiUs;
    while (mant > 0xffff && expo < 31)
    {
        mant >>= 1;
        expo++;
    }
    p.wakeIntervalExponent = expo;
    p.wakeIntervalMantissa = static_cast<uint16_t>(mant);
    p.targetWakeTime = targetWakeTime;
    // Wake duration unit = 256 us; nominal min wake duration field is 1 octet.
    const uint64_t wdUnits = static_cast<uint64_t>(nominalWakeDuration.GetMicroSeconds()) / 256u;
    p.nominalMinWakeDuration = static_cast<uint8_t>(std::min<uint64_t>(wdUnits, 255u));
    hdr.m_twt.m_individualParams = p;

    if (m_setupTxCb)
    {
        m_setupTxCb(peer, hdr);
    }
}

void
TwtManager::TeardownIndividualTwt(Mac48Address peer, uint8_t flowId)
{
    NS_LOG_FUNCTION(this << peer << +flowId);
    const Key key{peer, flowId};
    auto it = m_agreements.find(key);
    if (it == m_agreements.end())
    {
        NS_LOG_WARN("teardown for unknown agreement (" << peer << ", " << +flowId << ")");
        return;
    }
    it->second.SetState(WifiTwtAgreementState::TornDown);
    if (m_agreementChangeCb)
    {
        m_agreementChangeCb(it->second, WifiTwtAgreementState::TornDown);
    }
    TwtTeardownHeader hdr;
    hdr.m_flowId = flowId;
    if (m_teardownTxCb)
    {
        m_teardownTxCb(peer, hdr);
    }
    m_agreements.erase(it);
}

void
TwtManager::OnTwtSetupRx(Mac48Address peer, const TwtSetupHeader& hdr)
{
    NS_LOG_FUNCTION(this << peer);
    NS_ABORT_MSG_IF(!hdr.m_twt.m_individualParams.has_value(),
                    "TwtSetup without individual params");
    const auto& p = *hdr.m_twt.m_individualParams;
    NS_ABORT_MSG_IF(p.flowId > 7, "TWT flow id out of range");

    const Key key{peer, p.flowId};

    if (p.command == WifiTwtSetupCommand::Accept)
    {
        // Responder accepted our request: promote agreement to Active.
        auto it = m_agreements.find(key);
        if (it != m_agreements.end())
        {
            it->second.SetState(WifiTwtAgreementState::Active);
            it->second.SetNextTwt(MicroSeconds(p.targetWakeTime));
            if (m_agreementChangeCb)
            {
                m_agreementChangeCb(it->second, WifiTwtAgreementState::Active);
            }
        }
        return;
    }

    if (p.command == WifiTwtSetupCommand::Reject)
    {
        m_agreements.erase(key);
        return;
    }

    // Request / Suggest / Demand from a peer: we are responder.
    const uint64_t wiUs = static_cast<uint64_t>(p.wakeIntervalMantissa) << p.wakeIntervalExponent;
    const Time wakeInterval = MicroSeconds(wiUs);
    const Time nominalWakeDuration = MicroSeconds(static_cast<uint64_t>(p.nominalMinWakeDuration) *
                                                  256u);
    WifiTwtAgreement agreement(p.flowId,
                               peer,
                               /*requestingNode*/ false,
                               p.implicit,
                               p.unannounced,
                               p.triggerBased,
                               wakeInterval,
                               nominalWakeDuration,
                               MicroSeconds(p.targetWakeTime));
    agreement.SetState(WifiTwtAgreementState::Active);
    m_agreements[key] = agreement;
    if (m_agreementChangeCb)
    {
        m_agreementChangeCb(m_agreements[key], WifiTwtAgreementState::Active);
    }

    // Reply with Accept (current policy).
    TwtSetupHeader resp;
    resp.m_dialogToken = hdr.m_dialogToken;
    resp.m_twt.m_control.negotiationType = WifiTwtNegotiationType::IndividualTwt;
    TwtElement::IndividualParams rp = p;
    rp.requester = false;
    rp.command = DEFAULT_RESPONSE_CMD;
    resp.m_twt.m_individualParams = rp;
    if (m_setupTxCb)
    {
        m_setupTxCb(peer, resp);
    }
}

void
TwtManager::OnTwtTeardownRx(Mac48Address peer, const TwtTeardownHeader& hdr)
{
    NS_LOG_FUNCTION(this << peer << +hdr.m_flowId);
    if (hdr.m_allTwt)
    {
        for (auto it = m_agreements.begin(); it != m_agreements.end();)
        {
            if (it->first.first == peer)
            {
                if (m_agreementChangeCb)
                {
                    m_agreementChangeCb(it->second, WifiTwtAgreementState::TornDown);
                }
                it = m_agreements.erase(it);
            }
            else
            {
                ++it;
            }
        }
        return;
    }
    if (auto it = m_agreements.find({peer, hdr.m_flowId}); it != m_agreements.end())
    {
        if (m_agreementChangeCb)
        {
            m_agreementChangeCb(it->second, WifiTwtAgreementState::TornDown);
        }
        m_agreements.erase(it);
    }
}

void
TwtManager::OnTwtInformationRx(Mac48Address peer, const TwtInformationHeader& hdr)
{
    NS_LOG_FUNCTION(this << peer << +hdr.m_flowId);
    auto it = m_agreements.find({peer, hdr.m_flowId});
    if (it == m_agreements.end())
    {
        NS_LOG_WARN("info for unknown agreement (" << peer << ", " << +hdr.m_flowId << ")");
        return;
    }
    if (hdr.m_nextTwtSubfieldSize != 0 && hdr.m_nextTwt != 0)
    {
        // Suspend until the indicated next TWT (TSF microseconds).
        it->second.SetState(WifiTwtAgreementState::Suspended);
        it->second.SetNextTwt(MicroSeconds(hdr.m_nextTwt));
        if (m_agreementChangeCb)
        {
            m_agreementChangeCb(it->second, WifiTwtAgreementState::Suspended);
        }
    }
    else
    {
        // Resume normal schedule.
        it->second.SetState(WifiTwtAgreementState::Active);
        if (m_agreementChangeCb)
        {
            m_agreementChangeCb(it->second, WifiTwtAgreementState::Active);
        }
    }
}

const WifiTwtAgreement*
TwtManager::GetAgreement(Mac48Address peer, uint8_t flowId) const
{
    auto it = m_agreements.find({peer, flowId});
    if (it == m_agreements.end())
    {
        return nullptr;
    }
    return &it->second;
}

} // namespace ns3
