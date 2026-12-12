# Wiring check for the pendant: find the LIS3DH on I2C (blue SDA on pad 0, yellow SCL on pad 3), read its ID and
# a few acceleration samples, then the battery-level pin (GPIO1, a 100k/100k divider).
from machine import Pin, I2C, ADC
import time

def g(lo, hi):
    x = lo | (hi << 8)
    if x & 0x8000:
        x -= 65536
    return (x >> 4) / 1000          # high-res, +-2 g: 1 mg per step

found = []
for sda, scl in ((0, 3), (3, 0)):
    i2c = I2C(0, sda=Pin(sda), scl=Pin(scl), freq=100000)
    found = i2c.scan()
    print("SDA GPIO%d, SCL GPIO%d: found %s" % (sda, scl, [hex(a) for a in found]))
    if 0x19 in found:
        break
if 0x19 in found:
    print("WHO_AM_I 0x%02x (0x33 = LIS3DH)" % i2c.readfrom_mem(0x19, 0x0F, 1)[0])
    i2c.writeto_mem(0x19, 0x20, b"\x57")   # 100 Hz, x y z on
    i2c.writeto_mem(0x19, 0x23, b"\x88")   # block update, high resolution, +-2 g
    time.sleep_ms(100)
    for _ in range(5):
        d = i2c.readfrom_mem(0x19, 0x28 | 0x80, 6)
        x, y, z = g(d[0], d[1]), g(d[2], d[3]), g(d[4], d[5])
        print("x %+.2f  y %+.2f  z %+.2f g   total %.2f g" % (x, y, z, (x * x + y * y + z * z) ** 0.5))
        time.sleep_ms(200)
adc = ADC(Pin(1))
adc.atten(ADC.ATTN_11DB)
uv = adc.read_uv()
print("battery pin %d mV, so VBAT about %.2f V (no battery: the charger's output, meaningless)" % (uv // 1000, 2 * uv / 1e6))
