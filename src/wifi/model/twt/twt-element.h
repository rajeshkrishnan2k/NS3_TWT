/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Reference: IEEE 802.11-2020 9.4.2.199 (TWT element).
 *            Element ID 216 (Table 9-92).
 */

#ifndef TWT_ELEMENT_H
#define TWT_ELEMENT_H

#include "wifi-twt-agreement.h"

#include "ns3/wifi-information-element.h"

#include <optional>

namespace ns3
{

/**
 * @brief TWT Negotiation Type field values.
 * @ingroup wifi
 *
 * IEEE 802.11-2020 Table 9-296 (TWT Negotiation Type field).
 */
enum class WifiTwtNegotiationType : uint8_t
{
    IndividualTwt = 0, ///< individual TWT, parameter set sent by either STA
    WakeTbttInfo = 1,  ///< wake TBTT info from non-AP STA
    BroadcastIes = 2,  ///< broadcast TWT element(s) in management frame
    BroadcastSched = 3 ///< broadcast TWT schedule element(s) in beacon
};

/**
 * @brief TWT element (IEEE 802.11-2020 9.4.2.199).
 * @ingroup wifi
 *
 * This implementation covers the **individual TWT** parameter set body
 * only (Negotiation Type 0/1). Broadcast TWT body layout is deferred and
 * will be added when broadcast TWT support is implemented.
 *
 * Wire format (no NDP Paging, individual TWT, 15 octets total):
 * @verbatim
 * +--------+----------------------+--------------------+----------+----------+----------+
 * | Ctrl 1B|     Request Type 2B  | Target Wake Time 8B|  WD 1B   | Mant. 2B | Chan. 1B |
 * +--------+----------------------+--------------------+----------+----------+----------+
 * @endverbatim
 *
 * Control octet (Figure 9-590):
 *   bit0  NDP Paging Indicator       (always 0 in this implementation)
 *   bit1  Responder PM Mode
 *   bit23 Negotiation Type           (00 = individual)
 *   bit4  TWT Information Frame Disabled
 *   bit5  Wake Duration Unit         (0 = 256 us, 1 = TU = 1024 us)
 *   bit67 reserved
 *
 * Request Type (Figure 9-592):
 *   bit0    TWT Request              (1 = requesting STA)
 *   bit1-3  TWT Setup Command        (see WifiTwtSetupCommand)
 *   bit4    Trigger
 *   bit5    Implicit
 *   bit6    Flow Type                (0 = announced, 1 = unannounced)
 *   bit7-9  TWT Flow Identifier
 *   bit10-14 TWT Wake Interval Exponent
 *   bit15   TWT Protection
 */
class TwtElement : public WifiInformationElement
{
  public:
    /// Control field (1 octet).
    struct ControlField
    {
        bool ndpPagingIndicator{false}; ///< always 0 in this implementation
        bool responderPmMode{false};    ///< Responder PM Mode
        WifiTwtNegotiationType negotiationType{
            WifiTwtNegotiationType::IndividualTwt};  ///< Negotiation Type
        bool infoFrameDisabled{false};               ///< TWT Information Frame Disabled
        bool wakeDurationUnitIs1024Us{false};        ///< 0 = 256 us, 1 = TU (1024 us)
    };

    /// Broadcast TWT parameter set (Negotiation Type 3, IEEE 802.11-2020 9.4.2.199).
    ///
    /// Wire layout (16 octets, no NDP Paging):
    ///   Request Type (2B)
    ///   Target Wake Time (8B)
    ///   Nominal Min TWT Wake Duration (1B)
    ///   TWT Wake Interval Mantissa (2B)
    ///   Broadcast TWT Persistence (1B)
    ///   Broadcast TWT Info (2B)  -- truncated reserved layout in this impl
    /// Total: 16B (we encode without the 2B BroadcastTwtInfo placeholder, see GetInformationFieldSize).
    ///
    /// Request Type bit layout (Figure 9-593):
    ///   bit0     TWT Request
    ///   bit1-3   TWT Setup Command
    ///   bit4     Trigger
    ///   bit5     Last Broadcast Parameter Set
    ///   bit6     Flow Type (0=announced, 1=unannounced)
    ///   bit7-9   Broadcast TWT Recommendation (3 bits)
    ///   bit10-14 TWT Wake Interval Exponent (5 bits)
    ///   bit15    Reserved
    /// (BTWT ID lives in the Broadcast TWT Info field; this implementation
    /// keeps it as a separate struct member and serialises into the dedicated
    /// 1-octet Persistence field; full Info-field handling is deferred.)
    struct BroadcastParams
    {
        bool requester{false};                             ///< TWT Request bit
        WifiTwtSetupCommand command{WifiTwtSetupCommand::Request}; ///< Setup Command
        bool triggerBased{false};                          ///< Trigger
        bool lastBroadcastParamSet{false};                 ///< Last Broadcast Parameter Set
        bool unannounced{true};                            ///< Flow Type
        uint8_t btwtRecommendation{0};                     ///< Broadcast TWT Recommendation (3 bits)
        uint8_t wakeIntervalExponent{0};                   ///< Wake Interval Exponent (5 bits)
        uint64_t targetWakeTime{0};                        ///< Target Wake Time (TSF µs)
        uint8_t nominalMinWakeDuration{0};                 ///< Nominal Min Wake Duration units
        uint16_t wakeIntervalMantissa{0};                  ///< Wake Interval Mantissa
        uint8_t btwtId{0};                                 ///< Broadcast TWT ID (0..31)
        uint8_t broadcastPersistence{0};                   ///< Persistence (TBTTs)
    };

    /// Individual TWT parameter set (Negotiation Type 0/1).
    struct IndividualParams
    {
        bool requester{true};                              ///< Request bit
        WifiTwtSetupCommand command{WifiTwtSetupCommand::Request}; ///< Setup Command
        bool triggerBased{false};                          ///< Trigger
        bool implicit{true};                               ///< Implicit
        bool unannounced{true};                            ///< Flow Type (1 = unannounced)
        uint8_t flowId{0};                                 ///< TWT Flow Identifier (0..7)
        uint8_t wakeIntervalExponent{0};                   ///< Wake Interval Exponent (0..31)
        bool protection{false};                            ///< TWT Protection
        uint64_t targetWakeTime{0};                        ///< Target Wake Time (TSF µs)
        uint8_t nominalMinWakeDuration{0};                 ///< NominalMinWakeDuration (in WD unit)
        uint16_t wakeIntervalMantissa{0};                  ///< Wake Interval Mantissa
        uint8_t twtChannel{0};                             ///< TWT Channel (0 in non-S1G)
    };

    ControlField m_control;                                ///< Control field
    std::optional<IndividualParams> m_individualParams;    ///< present for individual TWT
    std::optional<BroadcastParams> m_broadcastParams;      ///< present for broadcast TWT

    WifiInformationElementId ElementId() const override;
    void Print(std::ostream& os) const override;

  private:
    uint16_t GetInformationFieldSize() const override;
    void SerializeInformationField(Buffer::Iterator start) const override;
    uint16_t DeserializeInformationField(Buffer::Iterator start, uint16_t length) override;
};

} // namespace ns3

#endif /* TWT_ELEMENT_H */
