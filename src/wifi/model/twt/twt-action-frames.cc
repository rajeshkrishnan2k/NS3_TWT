/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "twt-action-frames.h"

#include "ns3/abort.h"

namespace ns3
{

NS_OBJECT_ENSURE_REGISTERED(TwtSetupHeader);
NS_OBJECT_ENSURE_REGISTERED(TwtTeardownHeader);
NS_OBJECT_ENSURE_REGISTERED(TwtInformationHeader);

// ---------------------------------------------------------------------------
// TwtSetupHeader
// ---------------------------------------------------------------------------

TypeId
TwtSetupHeader::GetTypeId()
{
    static TypeId tid = TypeId("ns3::TwtSetupHeader")
                            .SetParent<Header>()
                            .SetGroupName("Wifi")
                            .AddConstructor<TwtSetupHeader>();
    return tid;
}

TypeId
TwtSetupHeader::GetInstanceTypeId() const
{
    return GetTypeId();
}

void
TwtSetupHeader::Print(std::ostream& os) const
{
    os << "dialogToken=" << +m_dialogToken << " ";
    m_twt.Print(os);
}

uint32_t
TwtSetupHeader::GetSerializedSize() const
{
    return 1 + m_twt.GetSerializedSize();
}

void
TwtSetupHeader::Serialize(Buffer::Iterator start) const
{
    start.WriteU8(m_dialogToken);
    m_twt.Serialize(start);
}

uint32_t
TwtSetupHeader::Deserialize(Buffer::Iterator start)
{
    Buffer::Iterator i = start;
    m_dialogToken = i.ReadU8();
    auto end = m_twt.Deserialize(i);
    return end.GetDistanceFrom(start);
}

// ---------------------------------------------------------------------------
// TwtTeardownHeader
// ---------------------------------------------------------------------------

TypeId
TwtTeardownHeader::GetTypeId()
{
    static TypeId tid = TypeId("ns3::TwtTeardownHeader")
                            .SetParent<Header>()
                            .SetGroupName("Wifi")
                            .AddConstructor<TwtTeardownHeader>();
    return tid;
}

TypeId
TwtTeardownHeader::GetInstanceTypeId() const
{
    return GetTypeId();
}

void
TwtTeardownHeader::Print(std::ostream& os) const
{
    os << "TwtTeardown[flow=" << +m_flowId << " allTwt=" << m_allTwt << "]";
}

uint32_t
TwtTeardownHeader::GetSerializedSize() const
{
    return 1;
}

void
TwtTeardownHeader::Serialize(Buffer::Iterator start) const
{
    uint8_t b = (m_flowId & 0x07) | (m_allTwt ? (1u << 6) : 0u) |
                (m_negotiationTypeMsb ? (1u << 7) : 0u);
    start.WriteU8(b);
}

uint32_t
TwtTeardownHeader::Deserialize(Buffer::Iterator start)
{
    Buffer::Iterator i = start;
    const uint8_t b = i.ReadU8();
    m_flowId = b & 0x07;
    m_allTwt = (b & (1u << 6)) != 0;
    m_negotiationTypeMsb = (b & (1u << 7)) != 0;
    return i.GetDistanceFrom(start);
}

// ---------------------------------------------------------------------------
// TwtInformationHeader
// ---------------------------------------------------------------------------

TypeId
TwtInformationHeader::GetTypeId()
{
    static TypeId tid = TypeId("ns3::TwtInformationHeader")
                            .SetParent<Header>()
                            .SetGroupName("Wifi")
                            .AddConstructor<TwtInformationHeader>();
    return tid;
}

TypeId
TwtInformationHeader::GetInstanceTypeId() const
{
    return GetTypeId();
}

void
TwtInformationHeader::Print(std::ostream& os) const
{
    os << "TwtInformation[flow=" << +m_flowId
       << " respReq=" << m_responseRequested
       << " nextReq=" << m_nextTwtRequest
       << " nxtSize=" << +m_nextTwtSubfieldSize
       << " all=" << m_allTwt
       << " nextTwt=" << m_nextTwt << "]";
}

uint32_t
TwtInformationHeader::GetSerializedSize() const
{
    uint32_t bytes = 1; // TWT Information field control octet
    switch (m_nextTwtSubfieldSize)
    {
    case 0:
        break;
    case 1:
        bytes += 4;
        break;
    case 2:
        bytes += 6;
        break;
    case 3:
        bytes += 8;
        break;
    default:
        NS_ABORT_MSG("invalid next TWT subfield size");
    }
    return bytes;
}

void
TwtInformationHeader::Serialize(Buffer::Iterator start) const
{
    uint8_t b = (m_flowId & 0x07) | (m_responseRequested ? (1u << 3) : 0u) |
                (m_nextTwtRequest ? (1u << 4) : 0u) |
                ((m_nextTwtSubfieldSize & 0x03) << 5) |
                (m_allTwt ? (1u << 7) : 0u);
    start.WriteU8(b);
    switch (m_nextTwtSubfieldSize)
    {
    case 0:
        break;
    case 1:
        start.WriteU32(static_cast<uint32_t>(m_nextTwt));
        break;
    case 2:
        // 48 bits little-endian: write low 32 then high 16
        start.WriteU32(static_cast<uint32_t>(m_nextTwt & 0xffffffffULL));
        start.WriteU16(static_cast<uint16_t>((m_nextTwt >> 32) & 0xffffULL));
        break;
    case 3:
        start.WriteU64(m_nextTwt);
        break;
    default:
        NS_ABORT_MSG("invalid next TWT subfield size");
    }
}

uint32_t
TwtInformationHeader::Deserialize(Buffer::Iterator start)
{
    Buffer::Iterator i = start;
    const uint8_t b = i.ReadU8();
    m_flowId = b & 0x07;
    m_responseRequested = (b & (1u << 3)) != 0;
    m_nextTwtRequest = (b & (1u << 4)) != 0;
    m_nextTwtSubfieldSize = (b >> 5) & 0x03;
    m_allTwt = (b & (1u << 7)) != 0;
    switch (m_nextTwtSubfieldSize)
    {
    case 0:
        m_nextTwt = 0;
        break;
    case 1:
        m_nextTwt = i.ReadU32();
        break;
    case 2: {
        const uint32_t lo = i.ReadU32();
        const uint16_t hi = i.ReadU16();
        m_nextTwt = (static_cast<uint64_t>(hi) << 32) | lo;
        break;
    }
    case 3:
        m_nextTwt = i.ReadU64();
        break;
    }
    return i.GetDistanceFrom(start);
}

} // namespace ns3
