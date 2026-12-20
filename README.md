# Remote Desktop

Новый проект удалённого рабочего стола на чистом C11. Архитектура рассчитана на Windows и дальнейшую поддержку Linux.

## Сборка

```powershell
cmake -S . -B build
cmake --build build --config Release
```

## AI-команды

Host пока работает в безопасном preview-режиме: команды не выполняются без отдельного подтверждения оператора.

```json
{"action":"move_mouse","x":400,"y":300}
{"action":"type_text","argument":"hello"}
{"action":"view_screen"}
```

Следующие модули: Windows Desktop Duplication/BitBlt захват экрана, WinSock transport, TLS/аутентификация и фактический ввод через SendInput.
