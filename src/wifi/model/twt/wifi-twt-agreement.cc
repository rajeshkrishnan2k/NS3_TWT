/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "wifi-twt-agreement.h"

namespace ns3
{

WifiTwtAgreement::WifiTwtAgreement(uint8_t flowId,
                                   Mac48Address peer,
                                   bool requestingNode,
                                   bool implicit,
                                   bool unannounced,
                                   bool triggerBased,
                                   Time wakeInterval,
                                   Time nominalWakeDuration,
                                   Time nextTwt)
    : m_flowId(flowId),
      m_peer(peer),
      m_requestingNode(requestingNode),
      m_implicit(implicit),
      m_unannounced(unannounced),
      m_triggerBased(triggerBased),
      m_wakeInterval(wakeInterval),
      m_nominalWakeDuration(nominalWakeDuration),
      m_nextTwt(nextTwt)
{
}

uint8_t
WifiTwtAgreement::GetFlowId() const
{
    return m_flowId;
}

Mac48Address
WifiTwtAgreement::GetPeer() const
{
    return m_peer;
}

bool
WifiTwtAgreement::IsRequestingNode() const
{
    return m_requestingNode;
}

bool
WifiTwtAgreement::IsImplicit() const
{
    return m_implicit;
}

bool
WifiTwtAgreement::IsUnannounced() const
{
    return m_unannounced;
}

bool
WifiTwtAgreement::IsTriggerBased() const
{
    return m_triggerBased;
}

Time
WifiTwtAgreement::GetWakeInterval() const
{
    return m_wakeInterval;
}

Time
WifiTwtAgreement::GetNominalWakeDuration() const
{
    return m_nominalWakeDuration;
}

Time
WifiTwtAgreement::GetNextTwt() const
{
    return m_nextTwt;
}

void
WifiTwtAgreement::SetNextTwt(Time nextTwt)
{
    m_nextTwt = nextTwt;
}

WifiTwtAgreementState
WifiTwtAgreement::GetState() const
{
    return m_state;
}

void
WifiTwtAgreement::SetState(WifiTwtAgreementState state)
{
    m_state = state;
}

std::ostream&
operator<<(std::ostream& os, const WifiTwtAgreement& a)
{
    os << "TWT[flow=" << +a.GetFlowId() << " peer=" << a.GetPeer()
       << " req=" << a.IsRequestingNode() << " impl=" << a.IsImplicit()
       << " unann=" << a.IsUnannounced() << " trig=" << a.IsTriggerBased()
       << " wakeInt=" << a.GetWakeInterval().As(Time::US)
       << " wakeDur=" << a.GetNominalWakeDuration().As(Time::US)
       << " nextTwt=" << a.GetNextTwt().As(Time::US)
       << " state=" << static_cast<uint32_t>(a.GetState()) << "]";
    return os;
}

} // namespace ns3
