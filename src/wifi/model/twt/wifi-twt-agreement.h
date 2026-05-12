/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Reference: IEEE 802.11-2020 11.21.x and 9.4.2.199 (TWT element).
 */

#ifndef WIFI_TWT_AGREEMENT_H
#define WIFI_TWT_AGREEMENT_H

#include "ns3/mac48-address.h"
#include "ns3/nstime.h"

#include <cstdint>
#include <ostream>

namespace ns3
{

/**
 * @brief State of a TWT agreement in the local TWT manager.
 * @ingroup wifi
 */
enum class WifiTwtAgreementState : uint8_t
{
    Idle = 0,      ///< no negotiation in flight
    SetupSent,     ///< Setup frame sent, awaiting response
    SetupReceived, ///< Setup frame received, response pending
    Active,        ///< agreement is active
    Suspended,     ///< suspended via TWT Information frame (NextTWT non-zero)
    TornDown       ///< terminal: agreement torn down
};

/**
 * @brief TWT Setup Command field values.
 * @ingroup wifi
 *
 * IEEE 802.11-2020 Table 9-298 (TWT Setup Command field).
 */
enum class WifiTwtSetupCommand : uint8_t
{
    Request = 0,
    Suggest = 1,
    Demand = 2,
    Grouping = 3,
    Accept = 4,
    Alternate = 5,
    Dictate = 6,
    Reject = 7
};

/**
 * @brief Parameters and state of a single individual TWT agreement.
 * @ingroup wifi
 *
 * One instance lives per (peer, flowId) pair in the TWT manager of each
 * peer. Broadcast TWT membership uses a separate type (deferred).
 */
class WifiTwtAgreement
{
  public:
    WifiTwtAgreement() = default;

    /**
     * @brief Construct an individual TWT agreement.
     *
     * @param flowId TWT Flow Identifier (0..7)
     * @param peer the peer MAC address
     * @param requestingNode true if this node is the requesting STA
     * @param implicit true for implicit, false for explicit
     * @param unannounced true for unannounced flow type, false for announced
     * @param triggerBased true for trigger-based, false for non-trigger-based
     * @param wakeInterval the agreed TWT Wake Interval
     * @param nominalWakeDuration the agreed Nominal Minimum TWT Wake Duration
     * @param nextTwt the absolute time of the first / next TWT SP start
     */
    WifiTwtAgreement(uint8_t flowId,
                     Mac48Address peer,
                     bool requestingNode,
                     bool implicit,
                     bool unannounced,
                     bool triggerBased,
                     Time wakeInterval,
                     Time nominalWakeDuration,
                     Time nextTwt);

    uint8_t GetFlowId() const;                  ///< @return Flow Identifier (0..7)
    Mac48Address GetPeer() const;               ///< @return peer MAC address
    bool IsRequestingNode() const;              ///< @return true if local node is requester
    bool IsImplicit() const;                    ///< @return true for implicit agreements
    bool IsUnannounced() const;                 ///< @return true for unannounced flow type
    bool IsTriggerBased() const;                ///< @return true for trigger-based agreements
    Time GetWakeInterval() const;               ///< @return TWT Wake Interval
    Time GetNominalWakeDuration() const;        ///< @return Nominal Minimum TWT Wake Duration
    Time GetNextTwt() const;                    ///< @return absolute time of next SP start
    void SetNextTwt(Time nextTwt);              ///< @param nextTwt new next SP start time
    WifiTwtAgreementState GetState() const;     ///< @return current state
    void SetState(WifiTwtAgreementState state); ///< @param state new state

  private:
    uint8_t m_flowId{0};                                        ///< Flow Identifier (0..7)
    Mac48Address m_peer;                                        ///< peer MAC address
    bool m_requestingNode{false};                               ///< local node is requester
    bool m_implicit{true};                                      ///< implicit agreement
    bool m_unannounced{true};                                   ///< unannounced flow type
    bool m_triggerBased{false};                                 ///< trigger-based agreement
    Time m_wakeInterval{0};                                     ///< TWT Wake Interval
    Time m_nominalWakeDuration{0};                              ///< Nominal Min Wake Duration
    Time m_nextTwt{0};                                          ///< absolute next SP start
    WifiTwtAgreementState m_state{WifiTwtAgreementState::Idle}; ///< current state
};

/**
 * @brief Stream insertion operator.
 *
 * @param os the output stream
 * @param agreement the agreement
 * @return a reference to the stream
 */
std::ostream& operator<<(std::ostream& os, const WifiTwtAgreement& agreement);

} // namespace ns3

#endif /* WIFI_TWT_AGREEMENT_H */
