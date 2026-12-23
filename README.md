# ws_esp

Прошивка термометра ESP32 и автономная USB-утилита wsesp.
[Требования и подключение](docs/README.md) · [Команды терминала](docs/serial.md)

## Инструменты разработчика

Для сборки всех комплектов на Linux нужны Git с полной историей ws_esp, GNU Make, компилятор C++17 (g++ для тестов),
Python 3.11 или новее с модулем venv, curl и Go 1.27.1. Для прошивки из исходников
используется PlatformIO Core 6.2.0. Arduino IDE не требуется. Для форматирования кода используются gofmt и clang-format.
Для проверки на устройстве нужны плата, USB-кабель с линиями данных и доступ к последовательному порту.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install platformio==6.2.0
make build
make cli
make test  # после make build, тестам нужны заголовки ArduinoJson
make dist
```

PlatformIO устанавливает компиляторы ESP32, Arduino, OneWire, DallasTemperature и ArduinoJson
по platformio.ini. Go загружает зависимости из go.mod. При первой сборке нужен интернет.
Для упаковки make dist скачивает готовые файлы esptool 5.7.0 из GitHub Releases
и сверяет SHA-256 по tools/assets.txt. Архивы появляются в dist/.
Для очистки результатов используйте `make clean`.

## Установка из архива

Распакуйте архив целиком. В нём уже есть wsesp, esptool и образы обеих плат.
Интернет и инструменты разработки для прошивки не требуются.
Скопируйте env.example в .env, укажите Wi-Fi и при необходимости параметры сервера.
Из каталога комплекта выполните `./wsesp list`, затем `./wsesp install --file .env`.
В Windows PowerShell используйте `.\wsesp.exe`. Для проверки связи с сервером нужна сеть.
