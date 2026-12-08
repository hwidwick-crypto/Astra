#pragma once

namespace Hijack {
	// Пробует по очереди несколько «горячих» экспортов юзермода и возвращает TRUE,
	// когда какой-то из них реально вызывается игрой и код запущен.
	// Одного TranslateMessage мало: не все движки его дергают в цикле сообщений.
	// moduleBase нужен, чтобы вызвать точку входа как CRT-стартап с валидным hinst.
	BOOLEAN HijackViaHook(Comm::Process &process, PVOID entry, PVOID moduleBase, DWORD timeoutMs = 4000);
}
