.. include:: replace.txt
.. highlight:: cpp

.. _sec-wifi-changelog-doc:

++++++++++++++++++++++++++++++++++++++++
API and behavior changes across releases
++++++++++++++++++++++++++++++++++++++++

This page tracks the most relevant changes to the API and behavior of the wifi
module occurred across the various releases of |ns3|.

Target Wake Time (TWT)
++++++++++++++++++++++

|ns3| now ships individual-TWT support for 802.11ax+ (see
:ref:`Target Wake Time (TWT) <sec-wifi-design-doc>` in the design page for
details). Two new objects are exposed on a wifi device:

* ``WifiTwtConfiguration`` (per ``WifiNetDevice``) carries the four HE
  Capabilities TWT bits (``TwtRequesterSupport``, ``TwtResponderSupport``,
  ``BroadcastTwtSupport``, ``FlexibleTwtScheduleSupport``) plus the
  ``TwtRequired`` bit advertised in HE Operation by APs. Defaults are all
  false; users must opt in explicitly.

* ``WifiMac::GetTwtManager()`` returns a ``Ptr<TwtManager>`` (created by
  ``WifiMac::DoInitialize`` only when at least one of TwtRequesterSupport /
  TwtResponderSupport is true). Use it to issue
  ``RequestIndividualTwt(...)`` and ``TeardownIndividualTwt(...)``.

To put a STA into TWT-aware power save, set its ``PowerSaveManager`` type to
``ns3::TwtPowerSaveManager`` via ``WifiMacHelper::SetPowerSaveManager(...)``.
The AP-side ``TwtScheduler`` is attached automatically to ``ApWifiMac`` when
the AP's ``WifiTwtConfiguration::TwtResponderSupport`` is true.

A new ``WifiQueueBlockedReason`` value, ``TWT_INACTIVE_SP``, is used by the
AP-side scheduler to block DL queues outside a STA's SP. This reason is
independent from ``POWER_SAVE_MODE``, so legacy PSM and TWT can coexist on
different STAs of the same AP.

For trigger-based TWT, install ``ns3::TwtAwareRrMultiUserScheduler`` on the AP
via ``WifiMacHelper::SetMultiUserScheduler``. This subclass of
``RrMultiUserScheduler`` consults the AP's ``TwtScheduler`` to skip
trigger-based TWT STAs that are currently outside their SP, preventing the
periodic UL OFDMA / BSRP Trigger Frames from waking such STAs. Note that the
test suite ``wifi-twt-trigger`` exercises only the AP-side gating (no STA UL
traffic); end-to-end UL-via-Trigger-Frame is delivered via the existing
``RrMultiUserScheduler`` machinery but is not asserted by the bundled test.

ChannelSettings attribute
+++++++++++++++++++++++++

Prior to ns-3.36, channels, channel widths, and operating bands were set
separately.  As of ns-3.36, a new tuple object that we call ChannelSettings has
consolidated all of these settings.  Users should specify the channel number,
channel width, frequency band, and primary channel index as a tuple (and
continue to set the Wi-Fi standard separately). Since ns-3.43, this attribute
can contain multiple tuples to support 80+80MHz operating channels.

For instance, where pre-ns-3.36 code may have said::

    WifiPhyHelper phy;
    phy.Set("ChannelNumber", UintegerValue(36));

the equivalent new code is::

    WifiPhyHelper phy;
    phy.Set("ChannelSettings", StringValue("{36, 20, BAND_5GHZ, 0}"));

which denotes that channel 36 is used on a 20 MHz channel in the 5GHz band,
and because a larger channel width greater than 20 MHz is not being used, there
is no need to indicate the primary 20 MHz channel so it is set to zero in the
last argument. Users can read :ref:`Channel-settings` for more details.
