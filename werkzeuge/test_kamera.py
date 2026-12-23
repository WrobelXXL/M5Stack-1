# Testet den Kamera-Modus per USB: simuliert Tasten und zeigt die Ausgabe
import serial, sys, time
sys.stdout.reconfigure(encoding='utf-8')
s = serial.Serial(); s.port = 'COM5'; s.baudrate = 115200; s.timeout = 0.2
s.dtr = False; s.rts = False; s.open()
s.rts = True; time.sleep(0.1); s.rts = False
def lese(sek):
    t = time.time(); o = b''
    while time.time() - t < sek: o += s.read(512)
    return o
out = b''
ende = time.time() + 25
while b'Abfragen/s' not in out and time.time() < ende: out += lese(0.3)   # bis das erste Bild da ist
# Aufruf z. B.: python test_kamera.py B:10 C:5   (Taste:Sekunden danach)
schritte = [a.split(':') for a in sys.argv[1:]] or [('C', 8), ('A', 8)]
for cmd, w in schritte:
    s.write((cmd + '\n').encode())
    out += ('\n>> ' + cmd + '\n').encode() + lese(float(w))
txt = out.decode('utf-8', errors='replace')
print(txt[txt.find('entry'):])
