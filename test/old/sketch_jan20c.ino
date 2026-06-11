void loop() {
  Serial.println(digitalRead(3));  // Должно быть 1, при нажатии - 0
  delay(100);
}
