/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef TWT_AWARE_RR_MU_SCHEDULER_H
#define TWT_AWARE_RR_MU_SCHEDULER_H

#include "ns3/rr-multi-user-scheduler.h"

namespace ns3
{

/**
 * @brief Round-robin Multi-User Scheduler that respects TWT agreements.
 * @ingroup wifi
 *
 * Subclass of `RrMultiUserScheduler`. Overrides `CanSolicitStaInBasicTf`
 * to skip trigger-based TWT STAs that are currently outside their
 * Service Period — so the AP does not wake them up with a Trigger Frame
 * during their TWT sleep windows. Inside an SP, the underlying RR
 * machinery is used as-is.
 *
 * Non-TWT STAs and non-trigger-based TWT STAs are not affected by this
 * filter (they fall through to the base `RrMultiUserScheduler`
 * decision).
 */
class TwtAwareRrMultiUserScheduler : public RrMultiUserScheduler
{
  public:
    /**
     * @brief Get the type ID.
     * @return the object TypeId
     */
    static TypeId GetTypeId();

    TwtAwareRrMultiUserScheduler();
    ~TwtAwareRrMultiUserScheduler() override;

  protected:
    bool CanSolicitStaInBasicTf(const MasterInfo& info) const override;
    bool CanSolicitStaInBsrpTf(const MasterInfo& info) const override;

  private:
    /// Common gate consulted by both Bsrp and Basic predicates.
    bool TwtAllowsSolicit(const MasterInfo& info) const;
};

} // namespace ns3

#endif /* TWT_AWARE_RR_MU_SCHEDULER_H */
