/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "wifi-twt-configuration.h"

#include "ns3/boolean.h"
#include "ns3/log.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("WifiTwtConfiguration");
NS_OBJECT_ENSURE_REGISTERED(WifiTwtConfiguration);

WifiTwtConfiguration::WifiTwtConfiguration()
{
    NS_LOG_FUNCTION(this);
}

TypeId
WifiTwtConfiguration::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::WifiTwtConfiguration")
            .SetParent<Object>()
            .SetGroupName("Wifi")
            .AddConstructor<WifiTwtConfiguration>()
            .AddAttribute("TwtRequesterSupport",
                          "Whether this device may act as a TWT requesting STA.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&WifiTwtConfiguration::m_twtRequesterSupport),
                          MakeBooleanChecker())
            .AddAttribute("TwtResponderSupport",
                          "Whether this device may act as a TWT responding STA.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&WifiTwtConfiguration::m_twtResponderSupport),
                          MakeBooleanChecker())
            .AddAttribute("BroadcastTwtSupport",
                          "Whether this device supports Broadcast TWT operation.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&WifiTwtConfiguration::m_broadcastTwtSupport),
                          MakeBooleanChecker())
            .AddAttribute("FlexibleTwtScheduleSupport",
                          "Whether this device supports Flexible TWT Schedule.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&WifiTwtConfiguration::m_flexibleTwtScheduleSupport),
                          MakeBooleanChecker())
            .AddAttribute("TwtRequired",
                          "Whether the AP requires associated STAs to use TWT (HE Operation bit).",
                          BooleanValue(false),
                          MakeBooleanAccessor(&WifiTwtConfiguration::m_twtRequired),
                          MakeBooleanChecker());
    return tid;
}

} // namespace ns3
