/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Reference: IEEE 802.11-2020 9.6.25 (S1G Action frames).
 *            Action frames carrying TWT element are sent under
 *            Category = S1G (22). Sub-action codes:
 *              TWT Setup       = 6
 *              TWT Teardown    = 7
 *              TWT Information = 11
 */

#ifndef TWT_ACTION_FRAMES_H
#define TWT_ACTION_FRAMES_H

#include "twt-element.h"

#include "ns3/header.h"

#include <cstdint>

namespace ns3
{

/**
 * @brief Body of a TWT Setup Action frame.
 * @ingroup wifi
 *
 * Carried inside the body of an S1G Action frame after the
 * Category and Action code octets (which are written by
 * WifiActionHeader). The body is a Dialog Token (1 octet)
 * followed by a TWT element.
 */
class TwtSetupHeader : public Header
{
  public:
    /// Dialog Token field (1 octet).
    uint8_t m_dialogToken{0};
    /// TWT element body.
    TwtElement m_twt;

    /**
     * @return the type ID
     */
    static TypeId GetTypeId();
    TypeId GetInstanceTypeId() const override;
    void Print(std::ostream& os) const override;
    uint32_t GetSerializedSize() const override;
    void Serialize(Buffer::Iterator start) const override;
    uint32_t Deserialize(Buffer::Iterator start) override;
};

/**
 * @brief Body of a TWT Teardown Action frame.
 * @ingroup wifi
 *
 * One-octet TWT Flow field per IEEE 802.11-2020 9.6.25.9
 * (B0..B2: Flow ID; B3..B6: Reserved; B7: Negotiation Type bit).
 */
class TwtTeardownHeader : public Header
{
  public:
    uint8_t m_flowId{0};        ///< TWT Flow Identifier (0..7)
    bool m_allTwt{false};       ///< if true, teardown applies to all flows for this peer
    bool m_negotiationTypeMsb{false}; ///< Negotiation Type MSB (0 for individual)

    static TypeId GetTypeId();
    TypeId GetInstanceTypeId() const override;
    void Print(std::ostream& os) const override;
    uint32_t GetSerializedSize() const override;
    void Serialize(Buffer::Iterator start) const override;
    uint32_t Deserialize(Buffer::Iterator start) override;
};

/**
 * @brief Body of a TWT Information Action frame.
 * @ingroup wifi
 *
 * IEEE 802.11-2020 9.6.25.10. Carries a TWT Information field with the
 * Flow Identifier, an optional Next TWT, etc. Minimal implementation
 * encodes flow id + Next TWT presence + optional next TWT (8 octets when
 * present).
 */
class TwtInformationHeader : public Header
{
  public:
    uint8_t m_flowId{0};             ///< TWT Flow Identifier
    bool m_responseRequested{false}; ///< Response Requested
    bool m_nextTwtRequest{false};    ///< Next TWT Request
    /// Next TWT Subfield Size: 0 = none, 1 = 32 bits, 2 = 48 bits, 3 = 64 bits
    uint8_t m_nextTwtSubfieldSize{0};
    bool m_allTwt{false};            ///< All TWT
    uint64_t m_nextTwt{0};           ///< Next TWT (units depend on subfield size)

    static TypeId GetTypeId();
    TypeId GetInstanceTypeId() const override;
    void Print(std::ostream& os) const override;
    uint32_t GetSerializedSize() const override;
    void Serialize(Buffer::Iterator start) const override;
    uint32_t Deserialize(Buffer::Iterator start) override;
};

} // namespace ns3

#endif /* TWT_ACTION_FRAMES_H */
