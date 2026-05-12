/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "twt-power-save-manager.h"

#include "ns3/log.h"
#include "ns3/qos-txop.h"
#include "ns3/simulator.h"
#include "ns3/sta-wifi-mac.h"
#include "ns3/wifi-mac-header.h"
#include "ns3/wifi-mpdu.h"
#include "ns3/wifi-phy.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("TwtPowerSaveManager");
NS_OBJECT_ENSURE_REGISTERED(TwtPowerSaveManager);

TypeId
TwtPowerSaveManager::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::TwtPowerSaveManager")
            .SetParent<DefaultPowerSaveManager>()
            .SetGroupName("Wifi")
            .AddConstructor<TwtPowerSaveManager>()
            .AddTraceSource("TwtSpStart",
                            "A TWT Service Period started.",
                            MakeTraceSourceAccessor(&TwtPowerSaveManager::m_spStart),
                            "ns3::TwtPowerSaveManager::SpEventCallback")
            .AddTraceSource("TwtSpEnd",
                            "A TWT Service Period ended.",
                            MakeTraceSourceAccessor(&TwtPowerSaveManager::m_spEnd),
                            "ns3::TwtPowerSaveManager::SpEventCallback");
    return tid;
}

TwtPowerSaveManager::TwtPowerSaveManager() = default;
TwtPowerSaveManager::~TwtPowerSaveManager() = default;

void
TwtPowerSaveManager::DoInitialize()
{
    DefaultPowerSaveManager::DoInitialize();
    // Auto-discover the TwtManager from the WifiMac, if available.
    if (auto sta = GetStaMac(); sta && !m_twtManager)
    {
        if (auto twt = sta->GetTwtManager(); twt)
        {
            SetTwtManager(twt);
        }
    }
}

void
TwtPowerSaveManager::SetTwtManager(Ptr<TwtManager> manager)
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
TwtPowerSaveManager::DoDispose()
{
    for (auto& [linkId, flows] : m_flows)
    {
        for (auto& [key, flow] : flows)
        {
            flow.spStartEvent.Cancel();
            flow.spEndEvent.Cancel();
        }
    }
    m_flows.clear();
    m_twtManager = nullptr;
    DefaultPowerSaveManager::DoDispose();
}

void
TwtPowerSaveManager::OnAgreementChanged(const WifiTwtAgreement& agreement,
                                       WifiTwtAgreementState newState)
{
    NS_LOG_FUNCTION(this << agreement << static_cast<uint32_t>(newState));
    // Single-link assumption for now: linkId 0.
    const linkId_t linkId = 0;
    const FlowKey key{agreement.GetPeer(), agreement.GetFlowId()};

    if (newState == WifiTwtAgreementState::Active)
    {
        ScheduledFlow& f = m_flows[linkId][key];
        f.spStartEvent.Cancel();
        f.spEndEvent.Cancel();
        f.agreement = agreement;
        f.inSp = false;
        ScheduleNextSp(linkId, key);
    }
    else
    {
        // Suspended or torn down: stop scheduling, clear in-SP if applicable.
        DropFlow(linkId, key);
    }
}

void
TwtPowerSaveManager::ScheduleNextSp(linkId_t linkId, FlowKey key)
{
    auto& flow = m_flows[linkId][key];
    Time delay = flow.agreement.GetNextTwt() - Simulator::Now();
    if (delay.IsNegative())
    {
        // Advance the SP anchor by whole wake intervals until in the future.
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
    NS_LOG_DEBUG("link " << +linkId << " peer " << key.first << " flow " << +key.second
                          << " next SP in " << delay.As(Time::US));
    flow.spStartEvent =
        Simulator::Schedule(delay, &TwtPowerSaveManager::OnSpStart, this, linkId, key);
}

void
TwtPowerSaveManager::OnSpStart(linkId_t linkId, FlowKey key)
{
    auto& flow = m_flows[linkId][key];
    flow.inSp = true;
    NS_LOG_DEBUG("SP start: peer " << key.first << " flow " << +key.second);
    m_spStart(key.first, key.second, linkId);

    // Wake PHY if it is asleep.
    if (auto staMac = GetStaMac(); staMac)
    {
        if (auto phy = staMac->GetWifiPhy(linkId); phy && phy->IsStateSleep())
        {
            phy->ResumeFromSleep();
        }
    }

    // Announced TWT: signal awakening to the AP by enqueuing a QoS-Null with
    // Power Management = 0. The AP's TwtScheduler holds DL until this frame
    // is received (see IEEE 802.11-2020 11.21.6).
    if (!flow.agreement.IsUnannounced())
    {
        EmitWakeUpIndication(linkId, key.first);
    }

    flow.spEndEvent = Simulator::Schedule(flow.agreement.GetNominalWakeDuration(),
                                          &TwtPowerSaveManager::OnSpEnd,
                                          this,
                                          linkId,
                                          key);
}

void
TwtPowerSaveManager::EmitWakeUpIndication(linkId_t linkId, const Mac48Address& peer)
{
    auto staMac = GetStaMac();
    if (!staMac || !staMac->IsAssociated())
    {
        return;
    }
    auto txop = staMac->GetQosTxop(AC_BE);
    if (!txop)
    {
        return;
    }
    WifiMacHeader hdr(WIFI_MAC_QOSDATA_NULL);
    hdr.SetAddr1(peer);
    hdr.SetAddr2(staMac->GetAddress());
    hdr.SetAddr3(peer);
    hdr.SetDsTo();
    hdr.SetDsNotFrom();
    hdr.SetQosTid(0);
    hdr.SetQosNoAmsdu();
    hdr.SetNoRetry();
    hdr.SetNoMoreFragments();
    // PM=0 (we are awake)
    NS_LOG_DEBUG("Enqueueing TWT wake-up QoS-Null PM=0 to " << peer);
    txop->Queue(Create<WifiMpdu>(Create<Packet>(), hdr));
}

void
TwtPowerSaveManager::OnSpEnd(linkId_t linkId, FlowKey key)
{
    auto& flow = m_flows[linkId][key];
    flow.inSp = false;
    NS_LOG_DEBUG("SP end: peer " << key.first << " flow " << +key.second);
    m_spEnd(key.first, key.second, linkId);

    // Advance to the next SP.
    flow.agreement.SetNextTwt(flow.agreement.GetNextTwt() + flow.agreement.GetWakeInterval());
    ScheduleNextSp(linkId, key);

    // If there's no other reason to be awake, put the PHY to sleep until the
    // next SP. Unlike legacy PSM, a TWT agreement authorises sleep regardless
    // of the STA's PM mode (the agreement is the explicit contract).
    if (!InAnySp(linkId))
    {
        if (auto sta = GetStaMac(); sta)
        {
            if (auto phy = sta->GetWifiPhy(linkId); phy)
            {
                if (!phy->IsStateSleep() && !HasRequestedOrGainedChannel(linkId))
                {
                    phy->SetSleepMode(true);
                }
            }
        }
    }
}

bool
TwtPowerSaveManager::InAnySp(linkId_t linkId) const
{
    auto it = m_flows.find(linkId);
    if (it == m_flows.cend())
    {
        return false;
    }
    for (const auto& [key, flow] : it->second)
    {
        if (flow.inSp)
        {
            return true;
        }
    }
    return false;
}

bool
TwtPowerSaveManager::HasGatingAgreement(linkId_t linkId) const
{
    auto it = m_flows.find(linkId);
    if (it == m_flows.cend())
    {
        return false;
    }
    for (const auto& [key, flow] : it->second)
    {
        if (!flow.agreement.IsTriggerBased())
        {
            return true;
        }
    }
    return false;
}

void
TwtPowerSaveManager::DropFlow(linkId_t linkId, FlowKey key)
{
    auto linkIt = m_flows.find(linkId);
    if (linkIt == m_flows.end())
    {
        return;
    }
    auto flowIt = linkIt->second.find(key);
    if (flowIt == linkIt->second.end())
    {
        return;
    }
    flowIt->second.spStartEvent.Cancel();
    flowIt->second.spEndEvent.Cancel();
    linkIt->second.erase(flowIt);
}

void
TwtPowerSaveManager::DoNotifyRequestAccess(Ptr<Txop> txop, linkId_t linkId)
{
    // Outside any SP and at least one non-trigger-based agreement is active:
    // suppress UL access (do not call base class). The txop will retry on
    // the next channel-access tick or be released by SP-end logic.
    if (HasGatingAgreement(linkId) && !InAnySp(linkId))
    {
        NS_LOG_DEBUG("UL access suppressed: outside TWT SP on link " << +linkId);
        return;
    }
    DefaultPowerSaveManager::DoNotifyRequestAccess(txop, linkId);
}

} // namespace ns3
