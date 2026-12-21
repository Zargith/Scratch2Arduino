// Phone over Bluetooth: named "S2A-xxxx" like the Live program, pairing without a code.
void s2a_phone_begin() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  char name[16];
  snprintf(name, sizeof(name), "S2A-%02X%02X", mac[4], mac[5]);
  s2a_phone.enableSSP(false, false);
  s2a_phone.begin(name);
}
