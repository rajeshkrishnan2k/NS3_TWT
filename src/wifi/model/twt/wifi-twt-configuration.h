/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef WIFI_TWT_CONFIGURATION_H
#define WIFI_TWT_CONFIGURATION_H

#include "ns3/object.h"

namespace ns3
{

/**
 * @brief Target Wake Time configuration
 * @ingroup wifi
 *
 * Stores per-device TWT configuration used to advertise capabilities in HE
 * Capabilities and HE Operation elements and to drive the behaviour of the
 * TWT manager.
 */
class WifiTwtConfiguration : public Object
{
  public:
    WifiTwtConfiguration();

    /**
     * @brief Get the type ID.
     * @return the object TypeId
     */
    static TypeId GetTypeId();

    bool m_twtRequesterSupport{false};        ///< TWT Requester Support (HE Capabilities)
    bool m_twtResponderSupport{false};        ///< TWT Responder Support (HE Capabilities)
    bool m_broadcastTwtSupport{false};        ///< Broadcast TWT Support (HE Capabilities)
    bool m_flexibleTwtScheduleSupport{false}; ///< Flexible TWT Schedule Support (HE Capabilities)
    bool m_twtRequired{false};                ///< TWT Required (HE Operation, AP only)
};

} // namespace ns3

#endif /* WIFI_TWT_CONFIGURATION_H */
