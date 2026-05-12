/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef TWT_SCHEDULER_H
#define TWT_SCHEDULER_H

#include "twt-manager.h"

#include "ns3/event-id.h"
#include "ns3/object.h"
#include "ns3/packet.h"
#include "ns3/traced-callback.h"

#include <map>
#include <utility>

namespace ns3
{

class ApWifiMac;

/**
 * @brief AP-side TWT scheduler / DL gate.
 * @ingroup wifi
 *
 * Lives on the AP. Listens to the AP's `TwtManager` for per-(peer, flowId)
 * agreement state changes. While an agreement is Active, this scheduler
 * blocks downlink unicast traffic to that STA outside its TWT Service
 * Periods (using `WifiMac::BlockUnicastTxOnLinks` with reason
 * `TWT_INACTIVE_SP`) and unblocks at SP start. The buffered DL traffic
 * is flushed at the next SP boundary.
 *
 * Invariant: the AP never transmits a unicast DL frame to a TWT-active
 * STA outside that STA's SP, eliminating losses caused by the STA PHY
 * being asleep.
 */
class TwtScheduler : public Object
{
  public:
    /**
     * @return the object TypeId
     */
    static TypeId GetTypeId();

    TwtScheduler();
    ~TwtScheduler() override;

    /**
     * @param mac the AP MAC owning this scheduler
     */
    void SetWifiMac(Ptr<ApWifiMac> mac);

    /**
     * @param manager the AP's TwtManager. The scheduler registers as the
     *                manager's agreement-change observer.
     */
    void SetTwtManager(Ptr<TwtManager> manager);

    /**
     * @brief Query whether UL OFDMA solicitation to the given peer should be
     *        suppressed at the present moment.
     *
     * Returns true iff the peer has an Active trigger-based TWT agreement and
     * the peer is currently OUTSIDE its Service Period. The TWT-aware MU
     * scheduler consults this to skip trigger-based STAs in their off-SP
     * windows so they can sleep.
     *
     * @param peer the candidate peer MAC address (link or MLD address)
     * @return true iff the AP should not solicit this peer right now
     */
    bool ShouldSuppressUlMuSolicitation(const Mac48Address& peer) const;

  protected:
    void DoDispose() override;

  private:
    using FlowKey = std::pair<Mac48Address, uint8_t>;

    /// Per-flow scheduled state.
    struct ScheduledFlow
    {
        WifiTwtAgreement agreement; ///< agreement parameters
        EventId spStartEvent;       ///< event firing at next SP start
        EventId spEndEvent;         ///< event firing at SP end
        bool blocked{false};        ///< whether DL is currently blocked for this peer
        bool inSp{false};           ///< currently inside the SP window
        bool awaitingAnnouncement{false}; ///< announced flow waiting for STA wake-up indication
    };

    void OnAgreementChanged(const WifiTwtAgreement& agreement,
                            WifiTwtAgreementState newState);
    void ScheduleNextSp(FlowKey key);
    void OnSpStart(FlowKey key);
    void OnSpEnd(FlowKey key);
    void DropFlow(FlowKey key);
    void BlockDl(const Mac48Address& peer);
    void UnblockDl(const Mac48Address& peer);
    /**
     * @brief Trace sink: AP MAC received a frame; for an announced agreement
     *        whose SP is in progress, this releases the DL gate.
     */
    void OnMacRx(Ptr<const Packet> packet);

    Ptr<ApWifiMac> m_apMac;             ///< AP MAC
    Ptr<TwtManager> m_twtManager;       ///< AP's TWT manager
    std::map<FlowKey, ScheduledFlow> m_flows; ///< per-(peer, flow) schedule
    TracedCallback<Mac48Address, uint8_t> m_dlBlockedTrace;   ///< DL blocked
    TracedCallback<Mac48Address, uint8_t> m_dlUnblockedTrace; ///< DL unblocked
};

} // namespace ns3

#endif /* TWT_SCHEDULER_H */
