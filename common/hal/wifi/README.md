# Wi-Fi vendor HAL

An unchanged copy of the Android emulator's nl80211 HAL
(`device/generic/goldfish/wifi/wifi_hal`, Apache-2.0). It works with any mac80211 USB
dongle, for station and access point mode. RTT, GScan and offload are not supported.

`BOARD_WLAN_DEVICE := amlogic` selects it through `libwifi-hal-amlogic` in `Android.bp`.
The frameworks/opt/net/wifi patch loads the dongle's driver.
