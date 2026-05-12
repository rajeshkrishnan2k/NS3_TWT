/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "twt-element.h"

#include "ns3/abort.h"

namespace ns3
{

WifiInformationElementId
TwtElement::ElementId() const
{
    return IE_TWT;
}

uint16_t
TwtElement::GetInformationFieldSize() const
{
    NS_ABORT_MSG_IF(m_control.ndpPagingIndicator,
                    "TwtElement: NDP Paging not implemented");
    if (m_control.negotiationType == WifiTwtNegotiationType::IndividualTwt ||
        m_control.negotiationType == WifiTwtNegotiationType::WakeTbttInfo)
    {
        // Control(1) + RequestType(2) + TargetWakeTime(8) + NomMinWakeDur(1)
        //   + WakeIntervalMantissa(2) + TwtChannel(1) = 15
        return 15;
    }
    // Broadcast TWT (Negotiation Type 3) or BroadcastIes (2):
    //   Control(1) + RequestType(2) + TargetWakeTime(8) + NomMinWakeDur(1)
    //   + WakeIntervalMantissa(2) + BtwtIdAndPersistence(2) = 16
    return 16;
}

void
TwtElement::SerializeInformationField(Buffer::Iterator start) const
{
    // Control field (1B) — common to individual and broadcast layouts.
    uint8_t ctrl = 0;
    ctrl |= (m_control.ndpPagingIndicator ? 0x01 : 0x00);
    ctrl |= (m_control.responderPmMode ? 0x02 : 0x00);
    ctrl |= ((static_cast<uint8_t>(m_control.negotiationType) & 0x03) << 2);
    ctrl |= (m_control.infoFrameDisabled ? 0x10 : 0x00);
    ctrl |= (m_control.wakeDurationUnitIs1024Us ? 0x20 : 0x00);
    start.WriteU8(ctrl);

    if (m_control.negotiationType == WifiTwtNegotiationType::IndividualTwt ||
        m_control.negotiationType == WifiTwtNegotiationType::WakeTbttInfo)
    {
        NS_ABORT_MSG_IF(!m_individualParams.has_value(),
                        "TwtElement: individual params required for individual TWT");
        const auto& p = *m_individualParams;
        uint16_t rt = 0;
        rt |= (p.requester ? 0x0001 : 0x0000);
        rt |= ((static_cast<uint16_t>(p.command) & 0x07) << 1);
        rt |= (p.triggerBased ? (1u << 4) : 0u);
        rt |= (p.implicit ? (1u << 5) : 0u);
        rt |= (p.unannounced ? (1u << 6) : 0u);
        rt |= (static_cast<uint16_t>(p.flowId & 0x07) << 7);
        rt |= (static_cast<uint16_t>(p.wakeIntervalExponent & 0x1f) << 10);
        rt |= (p.protection ? (1u << 15) : 0u);
        start.WriteU16(rt);
        start.WriteU64(p.targetWakeTime);
        start.WriteU8(p.nominalMinWakeDuration);
        start.WriteU16(p.wakeIntervalMantissa);
        start.WriteU8(p.twtChannel);
        return;
    }

    // Broadcast TWT body
    NS_ABORT_MSG_IF(!m_broadcastParams.has_value(),
                    "TwtElement: broadcast params required for broadcast TWT");
    const auto& b = *m_broadcastParams;
    uint16_t rt = 0;
    rt |= (b.requester ? 0x0001 : 0x0000);
    rt |= ((static_cast<uint16_t>(b.command) & 0x07) << 1);
    rt |= (b.triggerBased ? (1u << 4) : 0u);
    rt |= (b.lastBroadcastParamSet ? (1u << 5) : 0u);
    rt |= (b.unannounced ? (1u << 6) : 0u);
    rt |= (static_cast<uint16_t>(b.btwtRecommendation & 0x07) << 7);
    rt |= (static_cast<uint16_t>(b.wakeIntervalExponent & 0x1f) << 10);
    start.WriteU16(rt);
    start.WriteU64(b.targetWakeTime);
    start.WriteU8(b.nominalMinWakeDuration);
    start.WriteU16(b.wakeIntervalMantissa);
    // 2B trailing field: low octet = BTWT ID (5 bits) | reserved, high octet = persistence
    start.WriteU8(b.btwtId & 0x1f);
    start.WriteU8(b.broadcastPersistence);
}

uint16_t
TwtElement::DeserializeInformationField(Buffer::Iterator start, uint16_t length)
{
    Buffer::Iterator i = start;
    const uint8_t ctrl = i.ReadU8();
    m_control.ndpPagingIndicator = (ctrl & 0x01) != 0;
    m_control.responderPmMode = (ctrl & 0x02) != 0;
    m_control.negotiationType =
        static_cast<WifiTwtNegotiationType>((ctrl >> 2) & 0x03);
    m_control.infoFrameDisabled = (ctrl & 0x10) != 0;
    m_control.wakeDurationUnitIs1024Us = (ctrl & 0x20) != 0;

    NS_ABORT_MSG_IF(m_control.ndpPagingIndicator,
                    "TwtElement: NDP Paging not implemented");

    if (m_control.negotiationType == WifiTwtNegotiationType::IndividualTwt ||
        m_control.negotiationType == WifiTwtNegotiationType::WakeTbttInfo)
    {
        NS_ABORT_MSG_IF(length < 15, "TwtElement: truncated individual body");
        IndividualParams p;
        const uint16_t rt = i.ReadU16();
        p.requester = (rt & 0x0001) != 0;
        p.command = static_cast<WifiTwtSetupCommand>((rt >> 1) & 0x07);
        p.triggerBased = (rt & (1u << 4)) != 0;
        p.implicit = (rt & (1u << 5)) != 0;
        p.unannounced = (rt & (1u << 6)) != 0;
        p.flowId = static_cast<uint8_t>((rt >> 7) & 0x07);
        p.wakeIntervalExponent = static_cast<uint8_t>((rt >> 10) & 0x1f);
        p.protection = (rt & (1u << 15)) != 0;
        p.targetWakeTime = i.ReadU64();
        p.nominalMinWakeDuration = i.ReadU8();
        p.wakeIntervalMantissa = i.ReadU16();
        p.twtChannel = i.ReadU8();
        m_individualParams = p;
        return 15;
    }

    NS_ABORT_MSG_IF(length < 16, "TwtElement: truncated broadcast body");
    BroadcastParams b;
    const uint16_t rt = i.ReadU16();
    b.requester = (rt & 0x0001) != 0;
    b.command = static_cast<WifiTwtSetupCommand>((rt >> 1) & 0x07);
    b.triggerBased = (rt & (1u << 4)) != 0;
    b.lastBroadcastParamSet = (rt & (1u << 5)) != 0;
    b.unannounced = (rt & (1u << 6)) != 0;
    b.btwtRecommendation = static_cast<uint8_t>((rt >> 7) & 0x07);
    b.wakeIntervalExponent = static_cast<uint8_t>((rt >> 10) & 0x1f);
    b.targetWakeTime = i.ReadU64();
    b.nominalMinWakeDuration = i.ReadU8();
    b.wakeIntervalMantissa = i.ReadU16();
    b.btwtId = static_cast<uint8_t>(i.ReadU8() & 0x1f);
    b.broadcastPersistence = i.ReadU8();
    m_broadcastParams = b;
    return 16;
}

void
TwtElement::Print(std::ostream& os) const
{
    os << "TwtElement[neg=" << static_cast<uint32_t>(m_control.negotiationType);
    if (m_individualParams.has_value())
    {
        const auto& p = *m_individualParams;
        os << " flow=" << +p.flowId << " cmd=" << static_cast<uint32_t>(p.command)
           << " req=" << p.requester << " impl=" << p.implicit << " unann=" << p.unannounced
           << " trig=" << p.triggerBased << " expo=" << +p.wakeIntervalExponent
           << " mant=" << p.wakeIntervalMantissa << " twt=" << p.targetWakeTime;
    }
    if (m_broadcastParams.has_value())
    {
        const auto& b = *m_broadcastParams;
        os << " btwtId=" << +b.btwtId << " cmd=" << static_cast<uint32_t>(b.command)
           << " trig=" << b.triggerBased << " expo=" << +b.wakeIntervalExponent
           << " mant=" << b.wakeIntervalMantissa << " twt=" << b.targetWakeTime
           << " persist=" << +b.broadcastPersistence;
    }
    os << "]";
}

} // namespace ns3
