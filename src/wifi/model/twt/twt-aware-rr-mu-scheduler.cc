/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "twt-aware-rr-mu-scheduler.h"

#include "twt-scheduler.h"

#include "ns3/ap-wifi-mac.h"
#include "ns3/log.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("TwtAwareRrMultiUserScheduler");
NS_OBJECT_ENSURE_REGISTERED(TwtAwareRrMultiUserScheduler);

TypeId
TwtAwareRrMultiUserScheduler::GetTypeId()
{
    static TypeId tid = TypeId("ns3::TwtAwareRrMultiUserScheduler")
                            .SetParent<RrMultiUserScheduler>()
                            .SetGroupName("Wifi")
                            .AddConstructor<TwtAwareRrMultiUserScheduler>();
    return tid;
}

TwtAwareRrMultiUserScheduler::TwtAwareRrMultiUserScheduler() = default;
TwtAwareRrMultiUserScheduler::~TwtAwareRrMultiUserScheduler() = default;

bool
TwtAwareRrMultiUserScheduler::TwtAllowsSolicit(const MasterInfo& info) const
{
    if (!m_apMac)
    {
        return true;
    }
    auto twtSched = m_apMac->GetTwtScheduler();
    if (!twtSched)
    {
        return true;
    }
    if (twtSched->ShouldSuppressUlMuSolicitation(info.address))
    {
        NS_LOG_DEBUG("Suppressing TF to " << info.address
                                          << " (trigger-based TWT, outside SP)");
        return false;
    }
    return true;
}

bool
TwtAwareRrMultiUserScheduler::CanSolicitStaInBasicTf(const MasterInfo& info) const
{
    return RrMultiUserScheduler::CanSolicitStaInBasicTf(info) && TwtAllowsSolicit(info);
}

bool
TwtAwareRrMultiUserScheduler::CanSolicitStaInBsrpTf(const MasterInfo& info) const
{
    return RrMultiUserScheduler::CanSolicitStaInBsrpTf(info) && TwtAllowsSolicit(info);
}

} // namespace ns3
