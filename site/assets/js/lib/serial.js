// Web Serial -> DeviceClient. Abre a porta a 115200 bps e baixa DTR/RTS logo em seguida: na CYD o RTS
// está ligado ao EN (reset) e o DTR ao GPIO0 (BOOT), como no serial_ota.py (s.dtr = s.rts = False).
import { DeviceClient, BAUD_RATE } from "./device.js";

export const serialSupported = () => typeof navigator !== "undefined" && "serial" in navigator;

export class SerialConnection {
  constructor({ onLog, onClose } = {}) {
    this.onLog = onLog;
    this.onClose = onClose;
    this.port = null;
    this.reader = null;
    this.writer = null;
    this.client = null;
    this.readLoop = null;
    this.closing = false;
  }

  /** Pede a porta ao usuário (precisa de um gesto: clique) e conecta. */
  async request() {
    const port = await navigator.serial.requestPort();
    await this.open(port);
  }

  async open(port) {
    this.port = port;
    await port.open({ baudRate: BAUD_RATE, bufferSize: 8192 });
    try {
      // O sistema pode abrir a porta com DTR e RTS ligados. A especificação diz que os sinais são
      // aplicados um de cada vez, sem ordem garantida; se o DTR descer primeiro, o estado intermediário
      // DTR=0/RTS=1 é justamente o que puxa o EN para baixo no circuito de auto-reset. Por isso o RTS
      // desce sozinho antes e depois vêm os dois.
      await port.setSignals({ requestToSend: false });
      await port.setSignals({ dataTerminalReady: false, requestToSend: false });
    } catch { /* alguns adaptadores não aceitam; a placa segue rodando */ }
    this.writer = port.writable.getWriter();
    this.client = new DeviceClient((bytes) => this.writer.write(bytes), { onLog: this.onLog });
    this.readLoop = this.pump();
    navigator.serial.addEventListener("disconnect", this.onDisconnect);
  }

  onDisconnect = (event) => {
    if (event.target === this.port) this.close(true);
  };

  async pump() {
    while (this.port?.readable && !this.closing) {
      this.reader = this.port.readable.getReader();
      try {
        for (;;) {
          const { value, done } = await this.reader.read();
          if (done) break;
          if (value?.length) this.client.feed(value);
        }
      } catch {
        // erro de enquadramento/paridade ou cabo removido: tenta seguir se a porta ainda estiver legível
      } finally {
        try { this.reader.releaseLock(); } catch { /* já liberado */ }
        this.reader = null;
      }
    }
    if (!this.closing) this.close(true);
  }

  async close(lost = false) {
    if (this.closing) return;
    this.closing = true;
    navigator.serial?.removeEventListener("disconnect", this.onDisconnect);
    this.client?.close();
    try { await this.reader?.cancel(); } catch { /* ignora */ }
    try { await this.readLoop; } catch { /* ignora */ }
    try { this.writer?.releaseLock(); } catch { /* ignora */ }
    try { await this.port?.close(); } catch { /* ignora */ }
    this.port = null;
    this.onClose?.(lost);
  }
}
