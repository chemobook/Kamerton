# Зарядка M5StickS3: что можно регулировать (по исходникам M5Unified в managed_components)

Источник: `managed_components/m5stack__m5unified/src/utility/Power_Class.inl`, `power/M5PM1_Class.*`.

- StickS3 питается через PMIC M5PM1. `Power_Class::_charge_control_caps()` для M5StickS3 отдаёт ТОЛЬКО `cap_set_charge_enable`.
- Можно: `M5.Power.setBatteryCharge(bool)`: включить/выключить зарядку (бит CHG_EN в регистре PWR_CFG PM1). Читать состояние: `M5pm1.getBatteryCharge(&en)`. Проверка возможностей: `M5.Power.getChargeControlCaps()`.
- Нельзя: `setChargeCurrent` и `setChargeVoltage` для PM1 это заглушки (в M5PM1_Class.hpp прямо написано: «PM1 has no charge current register»), возвращают false. Ток заряда уменьшить программно нельзя. Для AW32001 (Nesso N1), AXP2101, IP5306 такие функции есть, для StickS3 нет.
- `M5pm1.isCharging()` тоже заглушка (false); состояние заряда косвенно: `M5.Power.getChargeState()` и напряжение/ток (`getBatteryVoltage`, `getVBUSVoltage`). Ток батареи для PM1 в `getBatteryCurrent` не найден.
- Температура: в классе M5PM1 нет ни регистра, ни функции температуры (поиск «temp» пуст). Читать температуру PMIC или батареи через M5Unified нельзя. Есть только датчик внутри ESP32-S3 (`temperature_sensor_*`, он уже используется как `chip_c`). Защита зарядки по температуре батареи (NTC) в API не отражена; про железную защиту в исходниках сведений нет, нужен даташит PM1/платы.
- Практический вывод: единственный рычаг это пауза зарядки `setBatteryCharge(false)` (например, пока стик в глубоком ожидании и корпус горячий, или при заряде выше ~80%, если питание от USB). Побочный эффект: от USB стик тогда работает, а батарея не заряжается; не забыть включить обратно при выходе и при выключении. Не реализовано, это только выводы.
