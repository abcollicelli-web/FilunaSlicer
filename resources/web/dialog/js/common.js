function ClosePage() {
	var tSend = {};
	tSend['sequence_id'] = Math.round(new Date() / 1000);
	tSend['command'] = "close_page";
	SendWXMessage(JSON.stringify(tSend));
}

document.onkeydown = function (event) {
    var e = event || window.event || arguments.callee.caller.arguments[0];

    // Tab, Enter, Space and typing keep working; only the browser's own shortcuts are blocked.
    var alvo = e.target || {};
    var campo = /^(INPUT|TEXTAREA|SELECT)$/.test(alvo.tagName || "") || alvo.isContentEditable;
    if (!e.ctrlKey && !e.metaKey && !e.altKey && !/^F\d+$/.test(e.key || "")) return;
    if (campo && !e.altKey && /^([acvxyz]|Arrow.*|Home|End|Backspace|Delete)$/i.test(e.key || "")) return;

    if (window.event) {
        try { e.keyCode = 0; } catch (e) { }
        e.returnValue = false;
    }
};

window.addEventListener('wheel', function (event) {
    if (event.ctrlKey === true || event.metaKey) {
        event.preventDefault();
    }
}, { passive: false });
