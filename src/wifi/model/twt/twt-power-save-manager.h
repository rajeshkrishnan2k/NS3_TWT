/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef TWT_POWER_SAVE_MANAGER_H
#define TWT_POWER_SAVE_MANAGER_H

#include "twt-manager.h"

#include "ns3/default-power-save-manager.h"
#include "ns3/event-id.h"
#include "ns3/traced-callback.h"

#include <map>
#include <utility>

namespace ns3
{

/**
 * @brief TWT-aware Power Save Manager.
 * @ingroup wifi
 *
 * Subclasses DefaultPowerSaveManager. Maintains a per-(peer, flowId)
 * schedule of upcoming TWT Service Periods. While an agreement is Active:
 *   - The PHY is held awake during each SP.
 *   - Outside SPs, the PHY is allowed to sleep.
 *   - For non-trigger-based agreements, UL channel access is suppressed
 *     outside SPs.
 * If no TWT agreement is Active, behaviour is identical to
 * DefaultPowerSaveManager (legacy PSM).
 */
class TwtPowerSaveManager : public DefaultPowerSaveManager
{
  public:
    static TypeId GetTypeId();
    TwtPowerSaveManager();
    ~TwtPowerSaveManager() override;

    /**
     * @param manager the per-MAC TWT manager. The PSM registers a state-change
     *                callback so it learns when agreements transition to/from Active.
     */
    void SetTwtManager(Ptr<TwtManager> manager);

  protected:
    void DoInitialize() override;
    void DoNotifyRequestAccess(Ptr<Txop> txop, linkId_t linkId) override;
    void DoDispose() override;

  private:
    using FlowKey = std::pair<Mac48Address, uint8_t>;
    /// Per-link, per-(peer, flowId) tracked agreement.
    struct ScheduledFlow
    {
        WifiTwtAgreement agreement; ///< agreement parameters
        EventId spStartEvent;       ///< event firing at next SP start
        EventId spEndEvent;         ///< event firing at SP end
        bool inSp{false};           ///< currently inside an SP
    };

    /**
     * @brief Called by TwtManager whenever an agreement transitions state.
     *
     * @param agreement the agreement
     * @param newState  the new state
     */
    void OnAgreementChanged(const WifiTwtAgreement& agreement,
                            WifiTwtAgreementState newState);

    /**
     * @brief Schedule the next SP start/end for the given flow on the given link.
     */
    void ScheduleNextSp(linkId_t linkId, FlowKey key);

    /**
     * @brief Fired at SP start: hold PHY awake, mark in-SP.
     */
    void OnSpStart(linkId_t linkId, FlowKey key);

    /**
     * @brief Fired at SP end: clear in-SP, allow sleep, schedule next SP.
     */
    void OnSpEnd(linkId_t linkId, FlowKey key);

    /**
     * @return true if the local STA is currently inside any SP on the given link
     */
    bool InAnySp(linkId_t linkId) const;

    /**
     * @return true if the local STA has any active non-trigger-based agreement
     *         on the given link (UL access must be gated to within SPs)
     */
    bool HasGatingAgreement(linkId_t linkId) const;

    /**
     * @brief Cancel and remove all flow state for the given (peer, flowId).
     */
    void DropFlow(linkId_t linkId, FlowKey key);

    /**
     * @brief Send a QoS-Null with PM=0 to the AP at the start of an announced TWT SP.
     *
     * @param linkId the link to send on
     * @param peer the AP's MAC address
     */
    void EmitWakeUpIndication(linkId_t linkId, const Mac48Address& peer);

    Ptr<TwtManager> m_twtManager; ///< per-MAC TWT manager
    /// per-link, per-flow scheduled state
    std::map<linkId_t, std::map<FlowKey, ScheduledFlow>> m_flows;
    TracedCallback<Mac48Address, uint8_t, linkId_t> m_spStart; ///< SP start trace
    TracedCallback<Mac48Address, uint8_t, linkId_t> m_spEnd;   ///< SP end trace
};

} // namespace ns3

#endif /* TWT_POWER_SAVE_MANAGER_H */
