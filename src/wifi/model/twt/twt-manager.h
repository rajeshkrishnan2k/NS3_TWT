/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef TWT_MANAGER_H
#define TWT_MANAGER_H

#include "twt-action-frames.h"
#include "twt-element.h"
#include "wifi-twt-agreement.h"

#include "ns3/object.h"

#include <functional>
#include <map>
#include <utility>

namespace ns3
{

/**
 * @brief Per-MAC TWT agreement and Action frame state machine.
 * @ingroup wifi
 *
 * Owns the agreement table for one MAC entity (STA or AP). Provides a
 * pure logic API: callers feed in inbound Action-frame bodies via
 * OnTwtSetupRx / OnTwtTeardownRx / OnTwtInformationRx, and the manager
 * advances the per-(peer, flow) state machine and emits outbound
 * Action-frame bodies via the registered TX callback.
 *
 * MAC-side wiring (parsing the actual S1G Action frame off a packet,
 * delivering bodies to/from the wire) lives in StaWifiMac/ApWifiMac and
 * is added in the integration step that follows.
 */
class TwtManager : public Object
{
  public:
    /**
     * @return the object TypeId
     */
    static TypeId GetTypeId();

    TwtManager();
    ~TwtManager() override;

    /// Callback signature for outbound Action frame bodies.
    using SetupTxCallback = std::function<void(Mac48Address, TwtSetupHeader)>;
    using TeardownTxCallback = std::function<void(Mac48Address, TwtTeardownHeader)>;
    using InformationTxCallback = std::function<void(Mac48Address, TwtInformationHeader)>;
    /// Callback signature for agreement state-change notifications. Fires every
    /// time an agreement transitions to or from Active.
    using AgreementChangeCallback =
        std::function<void(const WifiTwtAgreement& agreement, WifiTwtAgreementState newState)>;

    /**
     * @param cb callback invoked when the manager wants to transmit a TWT Setup body
     */
    void SetSetupTxCallback(SetupTxCallback cb);
    /**
     * @param cb callback invoked when the manager wants to transmit a TWT Teardown body
     */
    void SetTeardownTxCallback(TeardownTxCallback cb);
    /**
     * @param cb callback invoked when the manager wants to transmit a TWT Information body
     */
    void SetInformationTxCallback(InformationTxCallback cb);

    /**
     * @param cb invoked whenever an agreement transitions to/from Active
     */
    void SetAgreementChangeCallback(AgreementChangeCallback cb);

    /**
     * @param thisIsAp true if the local node is the AP (responder by default)
     */
    void SetIsAp(bool thisIsAp);

    /**
     * @brief Initiate an individual TWT setup to the given peer.
     *
     * Sends a Setup Action frame body via the registered TX callback and
     * transitions the agreement to SetupSent.
     *
     * @param peer the peer MAC address
     * @param flowId the TWT flow identifier (0..7)
     * @param implicit true for implicit, false for explicit
     * @param unannounced true for unannounced flow type, false for announced
     * @param triggerBased true for trigger-based agreements
     * @param wakeInterval requested TWT Wake Interval
     * @param nominalWakeDuration requested Nominal Min TWT Wake Duration
     * @param targetWakeTime requested first SP start (TSF microseconds)
     */
    void RequestIndividualTwt(Mac48Address peer,
                              uint8_t flowId,
                              bool implicit,
                              bool unannounced,
                              bool triggerBased,
                              Time wakeInterval,
                              Time nominalWakeDuration,
                              uint64_t targetWakeTime);

    /**
     * @brief Tear down an active or pending TWT agreement.
     *
     * @param peer the peer MAC address
     * @param flowId the TWT Flow Identifier
     */
    void TeardownIndividualTwt(Mac48Address peer, uint8_t flowId);

    /**
     * @brief Handle an incoming TWT Setup Action frame body.
     *
     * @param peer the peer MAC address (TA of the Action frame)
     * @param hdr the parsed Setup body
     */
    void OnTwtSetupRx(Mac48Address peer, const TwtSetupHeader& hdr);

    /**
     * @brief Handle an incoming TWT Teardown Action frame body.
     *
     * @param peer the peer MAC address
     * @param hdr the parsed Teardown body
     */
    void OnTwtTeardownRx(Mac48Address peer, const TwtTeardownHeader& hdr);

    /**
     * @brief Handle an incoming TWT Information Action frame body.
     *
     * @param peer the peer MAC address
     * @param hdr the parsed Information body
     */
    void OnTwtInformationRx(Mac48Address peer, const TwtInformationHeader& hdr);

    /**
     * @param peer the peer MAC address
     * @param flowId the TWT Flow Identifier
     * @return pointer to the agreement, or nullptr if not present
     */
    const WifiTwtAgreement* GetAgreement(Mac48Address peer, uint8_t flowId) const;

  protected:
    void DoDispose() override;

  private:
    /// Acceptance policy used by the responder when replying to a Setup Request.
    /// In this iteration we always Accept the requester's parameters.
    /// Reject/Alternate/Suggest paths come with the AP-side scheduler in Phase 4.
    static constexpr WifiTwtSetupCommand DEFAULT_RESPONSE_CMD = WifiTwtSetupCommand::Accept;

    using Key = std::pair<Mac48Address, uint8_t>;
    std::map<Key, WifiTwtAgreement> m_agreements; ///< per (peer, flowId) agreement state
    SetupTxCallback m_setupTxCb;                  ///< outbound Setup body callback
    TeardownTxCallback m_teardownTxCb;            ///< outbound Teardown body callback
    InformationTxCallback m_informationTxCb;      ///< outbound Information body callback
    AgreementChangeCallback m_agreementChangeCb;  ///< per-agreement state-change notifier
    bool m_isAp{false};                           ///< this node is the AP / responder
    uint8_t m_dialogTokenSeq{1};                  ///< monotonically advanced dialog token
};

} // namespace ns3

#endif /* TWT_MANAGER_H */
