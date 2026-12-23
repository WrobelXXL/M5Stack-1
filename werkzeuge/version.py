# Läuft vor jedem Bauen (siehe platformio.ini) und schreibt Version und Bauzeit in den Code.
# GitHub gibt FIRMWARE_VERSION vor; am eigenen PC heißt die Version "lokal".
import os, secrets, time
Import("env")
version = os.environ.get("FIRMWARE_VERSION") or "lokal"
zeit = os.environ.get("FIRMWARE_ZEIT") or str(int(time.time()))
with open(os.path.join(env.subst("$PROJECT_INCLUDE_DIR"), "version_auto.h"), "w") as f:
    f.write(f'#define FIRMWARE_VERSION "{version}"\n#define FIRMWARE_ZEIT {int(zeit)}UL\n')
    if env["PIOENV"] == "test":      # Wegwerf-Passwort, damit sich Updates testen lassen
        f.write(f'#define TEST_PASSWORT "{secrets.token_hex(16)}"\n')
