const g = globalThis as unknown as { [key: string]: unknown };

(function () {
    if (!g['KeyboardEvent']) {
        g['KeyboardEvent'] = function (_eventType: string, _init: unknown) { return; };
    }
})();

export type CustomKeyboardEvent = KeyboardEvent;
