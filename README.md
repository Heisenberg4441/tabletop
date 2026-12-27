# Tabletop

Пять игр на общем движке Swift — косынка, техасский холдем, блэкджек, дурак и бильярд. Можно играть без сети. Состояние партий хранится на компьютере.

| Система | Интерфейс | Как запустить сборку из GitHub Actions |
| --- | --- | --- |
| macOS 14+ | AppKit и SceneKit. На macOS 26+ используется Liquid Glass, на более ранних версиях — NSVisualEffectView | Распакуйте ZIP для своей архитектуры, перенесите Tabletop.app в «Программы» |
| Windows x64 | WinUI 3, системная тема и Mica на поддерживаемых системах | Полностью распакуйте ZIP и запустите верхний Tabletop.exe |
| GNOME | GTK 4 и libadwaita | Установите DEB в Ubuntu или RPM в Fedora и откройте Tabletop в меню приложений |
| KDE Plasma | Qt 6 Widgets с системным стилем и значками | Тот же DEB или RPM сам выберет Qt в сеансе Plasma |

В Windows и Linux в косынке используются увеличенные карты и анимации раздачи, перемещения и переворота карт.

[Сборки и результаты тестов](https://github.com/Heisenberg4441/tabletop/actions/workflows/native-build.yml) доступны в разделе **Artifacts** выбранного запуска. Если GitHub упаковал артефакт в дополнительный ZIP, сначала распакуйте его. Сборки CI предназначены для тестирования. macOS использует локальную подпись без нотариального заверения, Windows — без подписи издателя. Русский перевод интерфейса доступен на macOS. В остальных оболочках интерфейс английский.

## macOS

Нужны Command Line Tools с SDK macOS 26 или новее и Python 3.

```bash
./build.sh
```

Скрипт запускает самотесты и игровые сценарии, проверяет привязки кнопок и меню, отрисовку, переводы и подпись. В каталоге build появятся Tabletop.app и ZIP для архитектуры компьютера. Параметр --debug ускоряет сборку. Для подписи сертификатом Developer ID Application задайте переменную DEVELOPER_ID с именем сертификата из связки ключей. Для публичного распространения отдельно нужны нотариальное заверение и прикрепление билета.

Обложки Windows и Linux можно обновить из оригинальной графики после сборки на Mac.

```bash
.build/release/Tabletop --covers platforms/covers
```

## Windows x64

Нужны Visual Studio с инструментами сборки C++, Windows SDK, Swift 6.2.3 и .NET 10 SDK. Запустите PowerShell в корне проекта.

```powershell
swift build -c release --build-path .build-windows
dotnet publish platforms/windows/Tabletop/Tabletop.csproj -c Release -r win-x64 --self-contained true -p:Platform=x64 -o release/ui
New-Item -ItemType Directory -Force release/ui/engine
Copy-Item .build-windows/release/Tabletop.exe release/ui/engine/
Copy-Item "$env:LOCALAPPDATA\Programs\Swift\Runtimes\6.2.3\usr\bin\*.dll" release/ui/engine/
Start-Process release/ui/Tabletop.exe
```

Папки engine и covers должны оставаться рядом с приложением. Партии и журнал ошибок запуска находятся в %LOCALAPPDATA%\Tabletop.

## Linux

CI создаёт сборки x86-64 в трёх артефактах:

- `tabletop-linux`: `tabletop-linux-amd64.deb` для Ubuntu 24.04 и `tabletop-linux-amd64.tar.gz`;
- `tabletop-fedora-rpm`: `tabletop-linux-x86_64.rpm`, собранный и проверенный в Fedora 44;
- `tabletop-linux-engine`: служебный движок Swift для сборки Fedora.

### Установка

В Ubuntu 24.04 установите DEB:

```bash
sudo apt install ./tabletop-linux-amd64.deb
```

В Fedora 44 установите RPM командой:

```bash
sudo dnf install "./tabletop-linux-$(rpm --eval '%{_arch}').rpm"
```

`dnf` автоматически установит библиотеки GTK, libadwaita, Qt и остальные зависимости. После установки откройте Tabletop в меню приложений GNOME или KDE Plasma либо выполните `tabletop`. RPM размещает программу, оболочки и движок в `/usr/lib64/tabletop`, DEB — в `/usr/lib/tabletop`; оба создают команду `/usr/bin/tabletop` и пункт меню `/usr/share/applications/com.tabletop.games.desktop`.

Вариант tar.gz запускается через `./tabletop/tabletop` после распаковки и требует системных библиотек выбранной оболочки. Для выбора вручную задайте `TABLETOP_DESKTOP=kde` или `TABLETOP_DESKTOP=gnome`. Оба интерфейса читают одни и те же файлы в `$XDG_DATA_HOME/tabletop` (обычно `~/.local/share/tabletop`).

### Сборка на Fedora 44

Нужен отдельно установленный Swift 6.2 или новее. Остальные инструменты и библиотеки устанавливаются через `dnf`:

```bash
sudo dnf install git tar gzip gcc gcc-c++ meson ninja-build pkgconf-pkg-config \
  gtk4-devel libadwaita-devel json-glib-devel qt6-qtbase-devel \
  rpm-build redhat-rpm-config desktop-file-utils dbus-daemon
swift build -c release --build-path .build-linux --static-swift-stdlib
meson setup --buildtype=release platforms/linux/build platforms/linux
ninja -C platforms/linux/build
meson test -C platforms/linux/build --print-errorlogs
platforms/linux/package-rpm.sh
```

Готовый пакет появится в `release/tabletop-linux-x86_64.rpm` на x86-64 или `release/tabletop-linux-aarch64.rpm` на AArch64. Скрипт определяет нативную архитектуру через `rpm --eval '%{_arch}'`, использует `rpmbuild`, включает обе оболочки, движок, обложки, значок и desktop-файл, а RPM автоматически записывает зависимости от используемых системных библиотек.

### Сборка на Ubuntu 24.04

Нужны Swift 6.2+, компиляторы C и C++ и следующие пакеты:

```bash
sudo apt install build-essential meson ninja-build pkg-config libgtk-4-dev libadwaita-1-dev libjson-glib-dev qt6-base-dev dpkg-dev
swift build -c release --build-path .build-linux --static-swift-stdlib
meson setup --buildtype=release platforms/linux/build platforms/linux
ninja -C platforms/linux/build
meson test -C platforms/linux/build --print-errorlogs
platforms/linux/package.sh
```

DEB и tar.gz появятся в `release/`. Для разработки одной оболочки можно отключить вторую параметром Meson `-Dkde=false` или `-Dgnome=false`. Обоим скриптам упаковки нужны обе оболочки. Переменная `TABLETOP_ENGINE` задаёт абсолютный путь к движку при разработке.

## Проверка

```bash
# macOS
python3 Tools/engine-smoke.py .build/release/Tabletop --engine
# Linux
python3 Tools/engine-smoke.py .build-linux/release/Tabletop
# Windows
python Tools/engine-smoke.py .build-windows/release/Tabletop.exe
```

Тест проверяет ходы и восстановление партий всех пяти игр, повторную ставку, защиту в дураке и траектории шаров. CI дополнительно выполняет тесты Meson, устанавливает DEB в Ubuntu и RPM в Fedora и запускает обе Linux-оболочки со всеми пятью играми под Xvfb и D-Bus. Windows-приложение проверяется после распаковки ZIP. Для этих проверок используются временные каталоги сохранений. RPM выкладывается в артефакты после успешной установки и проверки обеих оболочек в Fedora.
