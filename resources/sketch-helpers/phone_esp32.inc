// Phone over Bluetooth: named "Emboite-xxxx" like the Live program, pairing without a code.
void emb_phone_begin() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  char name[16];
  snprintf(name, sizeof(name), "Emboite-%02X%02X", mac[4], mac[5]);
  emb_phone.enableSSP(false, false);
  emb_phone.begin(name);
}
