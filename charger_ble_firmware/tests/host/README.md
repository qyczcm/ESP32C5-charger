# Wi-Fi rollback host tests

These tests compile the real `main/wifi_rollback.c` against small fake Wi-Fi
and NVS interfaces. From the project root, using a Windows TinyCC compiler:

```powershell
tcc -I tests/host -I main tests/host/test_wifi_rollback.c main/wifi_rollback.c -o $env:TEMP/charger-rollback-test.exe
& $env:TEMP/charger-rollback-test.exe
```

The fake models committed NVS writes and failure injection. It does not model
ESP-IDF event timing, radio behavior, flash hardware, or power loss.
