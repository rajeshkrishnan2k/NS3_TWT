/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "twt-scheduler.h"

#include "ns3/ap-wifi-mac.h"
#include "ns3/log.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"
#include "ns3/wifi-mac-header.h"
#include "ns3/wifi-mac-queue-scheduler.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("TwtScheduler");
NS_OBJECT_ENSURE_REGISTERED(TwtScheduler);

TypeId
TwtScheduler::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::TwtScheduler")
            .SetParent<Object>()
            .SetGroupName("Wifi")
            .AddConstructor<TwtScheduler>()
            .AddTraceSource("DlBlocked",
                            "DL traffic to a TWT STA blocked outside its SP.",
                            MakeTraceSourceAccessor(&TwtScheduler::m_dlBlockedTrace),
                            "ns3::TwtScheduler::DlGateCallback")
            .AddTraceSource("DlUnblocked",
                            "DL traffic to a TWT STA unblocked at SP start.",
                            MakeTraceSourceAccessor(&TwtScheduler::m_dlUnblockedTrace),
                            "ns3::TwtScheduler::DlGateCallback");
    return tid;
}

TwtScheduler::TwtScheduler() = default;
TwtScheduler::~TwtScheduler() = default;

void
TwtScheduler::SetWifiMac(Ptr<ApWifiMac> mac)
{
    m_apMac = mac;
    if (m_apMac)
    {
        // Subscribe to MAC RX so announced TWT can release the DL gate when the
        // STA's wake-up indication arrives.
        m_apMac->TraceConnectWithoutContext(
            "MacRx",
            MakeCallback(&TwtScheduler::OnMacRx, this));
    }
}

void
TwtScheduler::SetTwtManager(Ptr<TwtManager> manager)
{
    m_twtManager = manager;
    if (m_twtManager)
    {
        m_twtManager->SetAgreementChangeCallback(
            [this](const WifiTwtAgreement& a, WifiTwtAgreementState s) {
                OnAgreementChanged(a, s);
            });
    }
}

void
TwtScheduler::DoDispose()
{
    for (auto& [key, flow] : m_flows)
    {
        flow.spStartEvent.Cancel();
        flow.spEndEvent.Cancel();
        if (flow.blocked && m_apMac)
        {
            UnblockDl(key.first);
        }
    }
    m_flows.clear();
    m_apMac = nullptr;
    m_twtManager = nullptr;
    Object::DoDispose();
}

void
TwtScheduler::OnAgreementChanged(const WifiTwtAgreement& agreement,
                                 WifiTwtAgreementState newState)
{
    NS_LOG_FUNCTION(this << agreement << static_cast<uint32_t>(newState));
    const FlowKey key{agreement.GetPeer(), agreement.GetFlowId()};

    if (newState == WifiTwtAgreementState::Active)
    {
        ScheduledFlow& f = m_flows[key];
        f.spStartEvent.Cancel();
        f.spEndEvent.Cancel();
        f.agreement = agreement;
        // Do NOT block DL yet: the STA is still in normal mode until the first
        // SP boundary at `nextTwt`. Blocking now would also delay the AP's
        // own outbound Setup Accept response (a unicast mgmt frame) and drift
        // the schedule. The first OnSpEnd will start blocking.
        f.blocked = false;
        ScheduleNextSp(key);
        return;
    }

    // Suspended or torn down: unblock DL and clear schedule.
    DropFlow(key);
}

void
TwtScheduler::ScheduleNextSp(FlowKey key)
{
    auto& flow = m_flows[key];
    Time delay = flow.agreement.GetNextTwt() - Simulator::Now();
    if (delay.IsNegative())
    {
        const Time wi = flow.agreement.GetWakeInterval();
        if (wi.IsZero())
        {
            NS_LOG_WARN("TWT wake interval is zero; cannot schedule");
            return;
        }
        const auto missed =
            (Simulator::Now() - flow.agreement.GetNextTwt()).GetMicroSeconds() /
            wi.GetMicroSeconds();
        flow.agreement.SetNextTwt(flow.agreement.GetNextTwt() + (missed + 1) * wi);
        delay = flow.agreement.GetNextTwt() - Simulator::Now();
    }
    flow.spStartEvent =
        Simulator::Schedule(delay, &TwtScheduler::OnSpStart, this, key);
}

void
TwtScheduler::OnSpStart(FlowKey key)
{
    auto& flow = m_flows[key];
    flow.inSp = true;
    if (flow.agreement.IsUnannounced())
    {
        // Unannounced TWT: flush DL immediately.
        NS_LOG_DEBUG("TWT DL unblock (unannounced) peer " << key.first << " flow "
                                                          << +key.second);
        if (flow.blocked)
        {
            UnblockDl(key.first);
            flow.blocked = false;
        }
    }
    else
    {
        // Announced TWT: hold DL until the STA's wake-up indication
        // (any unicast frame from the STA, typically a QoS-Null PM=0).
        NS_LOG_DEBUG("TWT DL gated (announced) peer " << key.first << " flow "
                                                       << +key.second);
        flow.awaitingAnnouncement = true;
    }
    flow.spEndEvent = Simulator::Schedule(flow.agreement.GetNominalWakeDuration(),
                                          &TwtScheduler::OnSpEnd,
                                          this,
                                          key);
}

void
TwtScheduler::OnSpEnd(FlowKey key)
{
    auto& flow = m_flows[key];
    flow.inSp = false;
    flow.awaitingAnnouncement = false;
    NS_LOG_DEBUG("TWT DL block peer " << key.first << " flow " << +key.second);
    if (!flow.blocked)
    {
        BlockDl(key.first);
        flow.blocked = true;
    }
    flow.agreement.SetNextTwt(flow.agreement.GetNextTwt() + flow.agreement.GetWakeInterval());
    ScheduleNextSp(key);
}

bool
TwtScheduler::ShouldSuppressUlMuSolicitation(const Mac48Address& peer) const
{
    for (const auto& [key, flow] : m_flows)
    {
        if (key.first != peer)
        {
            continue;
        }
        if (!flow.agreement.IsTriggerBased())
        {
            continue;
        }
        // Trigger-based agreement: solicit only inside the SP.
        return !flow.inSp;
    }
    return false;
}

void
TwtScheduler::OnMacRx(Ptr<const Packet> packet)
{
    if (m_flows.empty())
    {
        return;
    }
    // The MacRx trace fires with the L3 payload (no MAC header). We need the
    // sender's MAC; the AP's WifiMac fires this trace AFTER stripping the
    // header. To recover the sender, we tap the per-link FEM's RX events
    // instead — but for the simple case, treat any MacRx during an active
    // announced SP as a wake-up indication (only the STA in that SP is
    // expected to be transmitting). We unblock all announced flows whose SP
    // is currently in progress.
    bool anyChange = false;
    for (auto& [key, flow] : m_flows)
    {
        if (flow.awaitingAnnouncement && flow.inSp && flow.blocked)
        {
            NS_LOG_DEBUG("Announced TWT wake-up triggered DL flush for peer "
                         << key.first);
            UnblockDl(key.first);
            flow.blocked = false;
            flow.awaitingAnnouncement = false;
            anyChange = true;
        }
    }
    (void)anyChange;
    (void)packet;
}

void
TwtScheduler::DropFlow(FlowKey key)
{
    auto it = m_flows.find(key);
    if (it == m_flows.end())
    {
        return;
    }
    it->second.spStartEvent.Cancel();
    it->second.spEndEvent.Cancel();
    if (it->second.blocked)
    {
        UnblockDl(key.first);
    }
    m_flows.erase(it);
}

void
TwtScheduler::BlockDl(const Mac48Address& peer)
{
    if (!m_apMac)
    {
        return;
    }
    for (const auto linkId : m_apMac->GetLinkIds())
    {
        m_apMac->BlockUnicastTxOnLinks(WifiQueueBlockedReason::TWT_INACTIVE_SP,
                                       peer,
                                       {linkId});
    }
    m_dlBlockedTrace(peer, 0);
}

void
TwtScheduler::UnblockDl(const Mac48Address& peer)
{
    if (!m_apMac)
    {
        return;
    }
    for (const auto linkId : m_apMac->GetLinkIds())
    {
        m_apMac->UnblockUnicastTxOnLinks(WifiQueueBlockedReason::TWT_INACTIVE_SP,
                                         peer,
                                         {linkId});
    }
    m_dlUnblockedTrace(peer, 0);
}

} // namespace ns3
