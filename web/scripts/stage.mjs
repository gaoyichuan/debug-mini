import { mkdir, readFile, writeFile } from 'node:fs/promises'

const bin = await readFile(
  new URL('../../firmware/build/flash_xip/output/demo.bin', import.meta.url),
)
const version = bin.toString('latin1').match(/2651-(0\.\d+\.\d+-isp)\x00/)?.[1]
if (
  !version ||
  !bin.includes('Debug Mini\0') ||
  !bin.includes('DMUPISP1') ||
  bin.readUInt32LE(0xc14) + 0x2c00 !== bin.length
) {
  throw new Error('Build Debug Mini with ./build.sh before staging')
}
const file = 'debug-mini-' + version + '.bin'
const output = new URL('../public/firmware/', import.meta.url)
await mkdir(output, { recursive: true })
await writeFile(new URL(file, output), bin)
const release = {
  product: 'Debug Mini',
  version,
  file,
  size: bin.length,
  changelog:
    process.argv[2] ||
    '3V3 和 5V 互切、ADJ 在线改压时保持供电，每 2 ms 调整 20 mV。保留冷启动和电源保护。',
}
await writeFile(new URL('latest.json', output), JSON.stringify(release, null, 2) + '\n')
console.log(file, bin.length, 'bytes')
