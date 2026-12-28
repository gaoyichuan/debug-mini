import { UiError, type MessageKey } from './i18n'
import { check, product, matches, romFilter } from './hid'

export interface Release {
  product: string
  version: string
  file: string
  size: number
  changelog: string
  changelogEn?: string
}
export interface Firmware {
  data: Uint8Array
  version: string
  name: string
}
export const manifestUrl = new URL('./firmware/latest.json', document.baseURI)
export const releaseUrl = (release: Release) => new URL(release.file, manifestUrl).href

export async function latest(): Promise<Release> {
  const response = await fetch(manifestUrl, { cache: 'no-store' })
  check(response.ok, 'noRelease')
  const r = await response.json()
  check(
    r.product === product &&
      typeof r.version === 'string' &&
      typeof r.file === 'string' &&
      r.file.endsWith('.bin') &&
      r.size > 0,
    'badManifest',
  )
  return r
}

const OFFSET = 0x400,
  FLASH_BASE = 0x80000000,
  XPI0 = 0x10000
export function firmware(buffer: ArrayBuffer, name: string): Firmware {
  const v = new DataView(buffer)
  const word = (n: number) => v.getUint32(n, true)
  check(
    buffer.byteLength > 0x2c00 &&
      buffer.byteLength <= 0x100000 - OFFSET &&
      word(0) === 0xfcf90002 &&
      word(4) === 5 &&
      word(8) === 0x1000 &&
      word(12) === 0 &&
      word(0xc14) + 0x2c00 === buffer.byteLength,
    'badImage',
  )
  const text = new TextDecoder('latin1').decode(buffer)
  const version = text.match(/2651-(0\.\d+\.\d+-isp)\x00/)?.[1]
  check(version && text.includes('Debug Mini\0') && text.includes('DMUPISP1'), 'wrongProduct')
  return { data: new Uint8Array(buffer), version, name }
}

export async function download(release: Release) {
  const response = await fetch(releaseUrl(release), { cache: 'no-store' })
  check(response.ok, 'downloadFailed')
  const image = firmware(await response.arrayBuffer(), release.file)
  check(image.version === release.version && image.data.length === release.size, 'fileMismatch')
  return image
}

type Progress = (percent: number, message: MessageKey) => void

// HPM5300 USB ISP. Chromium supplies report ID 2 separately from the 515 bytes.
// A response or the next read chunk can arrive before sendReport resolves.
class Rom {
  private queue: Uint8Array[] = []
  private wake?: (p: Uint8Array) => void
  constructor(private device: HIDDevice) {}
  private input = (event: HIDInputReportEvent) => {
    if (event.reportId !== 2) return
    const data = new Uint8Array(event.data.buffer, event.data.byteOffset, event.data.byteLength)
    if (this.wake) this.wake(data)
    else this.queue.push(data)
  }
  private next() {
    const early = this.queue.shift()
    if (early) return Promise.resolve(early)
    return new Promise<Uint8Array>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.wake = undefined
        reject(new UiError('romTimeout'))
      }, 6000)
      this.wake = (data) => {
        clearTimeout(timer)
        this.wake = undefined
        resolve(data)
      }
    })
  }
  private async send(kind: number, data?: Uint8Array) {
    const frame = new Uint8Array(515)
    frame[0] = kind
    if (data) {
      new DataView(frame.buffer).setUint16(1, data.length, true)
      frame.set(data, 3)
    }
    await this.device.sendReport(1, frame)
  }
  private async receive(kind: number) {
    const frame = await this.next()
    check(frame.length >= 3 && frame[0] === kind, 'romRejected')
    const length = frame[1] | (frame[2] << 8)
    check(length + 3 <= frame.length, 'romShort')
    if (kind === 0xa5) await this.send(0xa1)
    return frame.subarray(3, 3 + length)
  }
  private async command(op: number, args: number[], type = 0, data?: Uint8Array) {
    const n = 4 + 4 * args.length
    const packet = new Uint8Array(n + (data?.length ?? 0))
    packet.set([op, args.length, type, 0])
    const view = new DataView(packet.buffer)
    args.forEach((x, i) => view.setUint32(4 + 4 * i, x, true))
    if (data) packet.set(data, n)
    await this.send(0xa5, packet)
    await this.receive(0xa1)
  }
  private async response(op: number) {
    const reply = await this.receive(0xa5)
    check(reply.length >= 8 && reply[0] === op, 'romUnexpected')
    const code = new DataView(reply.buffer, reply.byteOffset).getUint32(4, true)
    check(!code, { key: 'romCommand', values: { op, code } })
  }
  private async write(address: number, memory: number, data: Uint8Array, progress?: (n: number) => void) {
    await this.command(4, [address, data.length, memory], 0, data.subarray(0, 496))
    for (let i = 496; i < data.length; i += 508) {
      await this.command(4, [], 1, data.subarray(i, i + 508))
      progress?.(Math.min(1, (i + 508) / data.length))
    }
    await this.response(4)
  }
  private async read(size: number, progress: (n: number) => void) {
    const data = new Uint8Array(size)
    await this.command(5, [FLASH_BASE, size, XPI0])
    await this.response(5)
    for (let i = 0; i < size;) {
      const next = (await this.receive(0xa5)).subarray(4)
      check(next.length && i + next.length <= size, 'flashLength')
      data.set(next, i)
      i += next.length
      progress(i / size)
    }
    return data
  }
  async program(image: Firmware, progress: Progress) {
    this.device.addEventListener('inputreport', this.input)
    try {
      progress(1, 'configureFlash')
      // Load the same NOR options as the application into ILM, then configure XPI0.
      await this.write(0x200, 0, image.data.subarray(0, 12))
      await this.command(3, [XPI0, 0x200], 2)
      await this.response(3)
      // Preserve the first 1 KiB and the trailing bytes of the last 4 KiB sector.
      const span = Math.ceil((OFFSET + image.data.length) / 4096) * 4096
      const expected = await this.read(span, (n) => progress(2 + n * 18, 'readSectors'))
      expected.set(image.data, OFFSET)
      await this.write(FLASH_BASE + OFFSET, XPI0, expected.subarray(OFFSET), (n) =>
        progress(20 + n * 54, 'writeFirmware'),
      )
      const actual = await this.read(span, (n) => progress(74 + n * 24, 'verifying'))
      check(
        actual.every((byte, i) => byte === expected[i]),
        'verifyFailed',
      )
      progress(99, 'restarting')
      await this.command(8, [0], 1)
      await this.response(8)
    } finally {
      this.device.removeEventListener('inputreport', this.input)
    }
  }
}

export async function flash(d: HIDDevice, image: Firmware, progress: Progress) {
  check(matches(d, romFilter), 'selectRom')
  await d.open()
  try {
    await new Rom(d).program(image, progress)
  } finally {
    await d.close().catch(() => {})
  }
}
