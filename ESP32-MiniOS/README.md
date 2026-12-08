# ESP32 MiniOS — Calculator + SPIFFS File Manager build

This project is a browser-accessible MiniOS prototype for the classic ESP32 DevKit V1 using ESP-IDF 5.x and FreeRTOS.

## Included applications

- **Calculator:** browser-based arithmetic calculator with addition, subtraction, multiplication, division, percentage, decimal, sign toggle, clear, backspace and keyboard input.
- **File Manager:** create, list, open, edit, save and delete text files stored persistently in the ESP32 SPIFFS flash partition. Each file is limited to 8 KB. Filenames are limited to 31 letters, digits, dots, dashes and underscores.
- **Processes:** lists registered MiniOS demo tasks and supports cooperative suspend, resume and terminate requests. The task state shown is the MiniOS application state, not the transient FreeRTOS scheduler state while a task sleeps.

SPIFFS is a flat filesystem. This version does not create real folders. Files remain in flash after a normal reboot. The SPIFFS partition is formatted automatically if it is blank or cannot be mounted; this applies only to the dedicated `storage` partition.

## Hardware and software

- ESP32 DevKit V1 (classic ESP32, 4 MB flash)
- ESP-IDF 5.x (the original project was developed with ESP-IDF 5.5.x)
- 2.4 GHz Wi-Fi
- VS Code with Espressif IDF extension or ESP-IDF terminal

## Important before building

1. Open `main/app_config.h` and set your 2.4 GHz Wi-Fi SSID and password.
2. The custom `partitions.csv` assumes a **4 MB flash chip**. The ESP32 board used by this project reported a 4 MB flash chip. Do not use this partition table on a board with a smaller flash chip.
3. The factory app partition is 1.5 MB and SPIFFS storage is about 2.4 MB.
4. If applying these files to an existing project, keep your current `main/app_config.h` so your Wi-Fi credentials are not replaced by the placeholders in this starter archive.

## Build and flash

From the project root:

```powershell
idf.py set-target esp32
idf.py fullclean
idf.py build
idf.py -p COMx flash monitor
```

Replace `COMx` with the ESP32 serial port. The partition table is changed in this build; the first boot initializes the dedicated SPIFFS storage partition. Do not run `erase_flash` unless you intentionally want to erase all flash contents, including NVS settings.

After boot, find the IP address in the serial monitor and open `http://ESP32_IP/` on a device connected to the same Wi-Fi network.

## File Manager API

- `GET /api/files` — list files
- `GET /api/files/read?name=notes.txt` — read a text file
- `POST /api/files/write?name=notes.txt` — write the raw text request body
- `POST /api/files/delete?name=notes.txt` — delete a file

File names are validated on the ESP32. Directory separators and path traversal are rejected.

## Process and system API

- `GET /api/system/info` — uptime, heap and registered task count
- `GET /api/processes` — registered MiniOS task records
- `POST /api/process/control` — suspend, resume or request termination

Example JSON body:

```json
{"id":2,"action":"suspend"}
```

Termination is cooperative. A task checks its stop request and exits itself rather than being forcibly deleted while it may own a resource.

## Limitations

- Calculator and File Manager interfaces run in the browser; the ESP32 serves their assets and stores files. They are not separate isolated operating-system processes.
- The registered Calculator and File Manager task entries are demo FreeRTOS tasks for the process-management demonstration.
- CPU percentage is intentionally shown as unavailable until ESP-IDF runtime statistics are configured.
- Per-task memory is stack high-water headroom, not total heap ownership.
- This is an embedded OS-management layer built on ESP-IDF/FreeRTOS, not a new standalone kernel.
- The HTTP interface is intended for a trusted local network. Add authentication before exposing it outside your LAN.
