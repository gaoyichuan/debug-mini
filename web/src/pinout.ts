// Rev2651. Each pair is one column on the front header, odd contact first.
// Keep the physical pin number independent of the viewing side and protocol.
type Direction = '输入' | '输出' | '双向' | '开漏' | '共地' | '差分' | '预留'
type Kind = 'ref' | 'power' | 'gnd' | 'dap' | 'uart' | 'aux' | 'can' | 'rs485' | 'spare'
type Signal = {
  net: string
  mark: string
  name: string
  kind: Kind
  direction: Direction
  target: string
  note: string
}
function signal(
  net: string,
  mark: string,
  name: string,
  kind: Kind,
  direction: Direction,
  target: string,
  note: string,
): Signal {
  return { net, mark, name, kind, direction, target, note }
}

const ground = signal(
  'GND',
  'GND',
  'GND',
  'gnd',
  '共地',
  'GND',
  '与目标板的信号地直接相连。所有 GND 脚在 Debug Mini 内部相通。',
)
const vout = signal(
  'VOUT',
  'OUT',
  'VOUT',
  'power',
  '输出',
  '电源输入',
  'J3-1 和 J3-2 是同一路受控电源。目标板自供电时，两脚都留空，移除 VOUT 与 VREF_IO 之间的跳帽。',
)
const io = signal(
  'VREF_IO',
  'VIO',
  'VREF',
  'ref',
  '输入',
  'I/O 电源',
  '从目标板引入主串口和 AUX 共用的逻辑电平参考。固件检测范围为 1.65–5.50 V。',
)
const headers = [
  {
    id: 'J2',
    title: 'SWD / JTAG',
    pins: [
      signal(
        'VTREF_DAP',
        'VTR',
        'VTref',
        'ref',
        '输入',
        '调试 I/O 电源',
        '从目标板引入调试电平参考，固件检测范围为 0.65–3.60 V。这个引脚不能向目标供电。',
      ),
      signal(
        'TGT_SWDIO_TMS',
        'DIO',
        'SWDIO',
        'dap',
        '双向',
        'SWDIO',
        'SWD 双向数据线。使用 JTAG 时，此脚输出 TMS。',
      ),
      ground,
      signal(
        'TGT_SWCLK_TCK',
        'CLK',
        'SWCLK',
        'dap',
        '输出',
        'SWCLK',
        'SWD 时钟输出。使用 JTAG 时，此脚输出 TCK。',
      ),
      ground,
      signal(
        'TGT_SWO_TDO',
        'SWO',
        'TDO',
        'dap',
        '输入',
        'TDO',
        '接目标板的 JTAG 数据输出。外壳标注 SWO，当前固件未启用 SWO 跟踪。',
      ),
      signal(
        'TGT_NTRST',
        'TRS',
        'nTRST',
        'dap',
        '开漏',
        'nTRST',
        '低电平复位 JTAG TAP。目标板没有此引脚时可留空。与 J2-10 的系统复位功能不同。',
      ),
      signal(
        'TGT_TDI',
        'TDI',
        'TDI',
        'dap',
        '输出',
        'TDI',
        '接目标板的 JTAG 数据输入。仅使用 SWD 时留空。',
      ),
      ground,
      signal(
        'TGT_NRESET',
        'RST',
        'nRESET',
        'dap',
        '开漏',
        'nRESET',
        '系统复位，低电平有效。可连接目标板的 nRST 或 RESETn。',
      ),
    ],
  },
  {
    id: 'J3',
    title: 'UART / AUX',
    pins: [
      vout,
      vout,
      io,
      ground,
      signal(
        'TGT_UART1_TX',
        'TXD',
        'TXD',
        'uart',
        '输出',
        'RXD',
        '主串口发送。接目标板的接收脚，用 J3-3 提供电平参考。',
      ),
      signal(
        'TGT_AUX_CH0',
        'AX0',
        'AUX TX',
        'aux',
        '输出',
        'RXD',
        'AUX 串口发送，使用独立的 AUX 串口设备。电平参考与主串口共用 J3-3。',
      ),
      signal(
        'TGT_UART1_RX',
        'RXD',
        'RXD',
        'uart',
        '输入',
        'TXD',
        '主串口接收。接目标板的发送脚，只读日志时可以不接 J3-5。',
      ),
      signal(
        'TGT_AUX_CH1',
        'AX1',
        'AUX RX',
        'aux',
        '输入',
        'TXD',
        'AUX 串口接收。接目标板的发送脚，与 J3-6 组成独立的第二路串口。',
      ),
      signal(
        'TGT_UART1_RTS',
        'RTS',
        'RTS',
        'uart',
        '输出',
        'CTS',
        '由主串口控制，低电平有效。需要时接目标 CTS，普通三线串口可留空。',
      ),
      signal(
        'TGT_AUX_CH2',
        'AX2',
        'AUX2',
        'spare',
        '预留',
        '留空',
        '当前固件只启用 AUX 的 TX 和 RX，未启用此脚的复用功能。',
      ),
      signal(
        'TGT_UART1_DTR',
        'DTR',
        'DTR',
        'uart',
        '输出',
        'DSR / 控制输入',
        '主串口 DTR，低电平有效。请按目标板控制电路的定义接线，不需要时留空。',
      ),
      signal(
        'TGT_AUX_CH3',
        'AX3',
        'AUX3',
        'spare',
        '预留',
        '留空',
        '当前固件未启用此脚的复用功能，不用作 AUX 流控。',
      ),
      ground,
      ground,
    ],
  },
  {
    id: 'J4',
    title: 'CAN / RS485',
    pins: [
      signal(
        'CAN_H',
        'CNH',
        'CAN H',
        'can',
        '差分',
        'CAN_H',
        'CAN / CAN-FD 高线，和 J4-2 成对连接。SW3 控制 CAN 的 120 Ω 终端。',
      ),
      signal(
        'CAN_L',
        'CNL',
        'CAN L',
        'can',
        '差分',
        'CAN_L',
        'CAN / CAN-FD 低线，和 J4-1 成对连接。SW3 控制 CAN 的 120 Ω 终端。',
      ),
      ground,
      ground,
      signal(
        'RS485_A',
        'RSA',
        'A (+)',
        'rs485',
        '差分',
        'A (+)',
        'RS485 半双工正端。对端的 A/B 命名可能不同，请核对正负极。SW4 控制 120 Ω 终端。',
      ),
      signal(
        'RS485_B',
        'RSB',
        'B (−)',
        'rs485',
        '差分',
        'B (−)',
        'RS485 半双工负端。对端的 A/B 命名可能不同，请核对正负极。SW4 控制 120 Ω 终端。',
      ),
    ],
  },
]
export const groups = headers.map((group) => ({
  ...group,
  pins: group.pins.map((p, i) => ({ ...p, port: group.id, num: i + 1, id: group.id + '-' + (i + 1) })),
}))
export type Pin = (typeof groups)[number]['pins'][number]
export const pins = groups.flatMap((g) => g.pins)

// Recommended wiring. Other common grounds remain available on the diagram.
function guide(label: string, header: string, main: number[], optional: number[], tip: string) {
  const at = (num: number) => pins.find((p) => p.id === header + '-' + num)!
  return { label, main: main.map(at), optional: optional.map(at), tip }
}
export const guides = [
  guide('SWD', 'J2', [2, 4, 1, 3], [10], '连接目标板的调试电平参考和 GND。需要复位控制时再接 nRESET。'),
  guide(
    'JTAG',
    'J2',
    [2, 4, 6, 8, 1, 3],
    [7, 10],
    'TDI 接 TDI，TDO 接 TDO。目标无 nTRST 时可由 TMS 复位 TAP。',
  ),
  guide(
    'UART',
    'J3',
    [5, 7, 3, 4],
    [9, 11],
    'TX 与 RX 交叉连接。只读目标日志时接 J3-7、J3-3 和 GND 即可。',
  ),
  guide('AUX', 'J3', [6, 8, 3, 4], [], '选择 AUX 串口。AX0 发送，AX1 接收。AX2、AX3 当前留空。'),
  guide('CAN-FD', 'J4', [1, 2, 3], [], 'H 接 H，L 接 L。SW3 控制 120 Ω 终端，仅在总线端点按需开启。'),
  guide(
    'RS485',
    'J4',
    [5, 6, 4],
    [],
    '按正负极连接，确认对端 A/B 定义。SW4 控制 120 Ω 终端，收发方向自动切换。',
  ),
  guide(
    '供电',
    'J3',
    [2, 4],
    [1, 3],
    '仅用于由探针供电的目标。先核对目标额定电压。需要同电压的串口参考时，才用跳帽短接 J3-1 和 J3-3。',
  ),
]
export type Guide = (typeof guides)[number]
export function includesPin(g: Guide, p: Pin) {
  return g.main.includes(p) || g.optional.includes(p)
}
export function defaultGuide(p: Pin) {
  if (p.kind === 'spare') return guides.find((g) => g.label === 'AUX')!
  return (
    guides.find((g) => g.main.includes(p)) ??
    guides.find((g) => g.optional.includes(p)) ??
    guides.find((g) => g.main[0].port === p.port)!
  )
}
export function describe(pin: Pin, mode: string): Pin {
  if (mode === 'JTAG') {
    if (pin.num === 2 && pin.port === 'J2')
      return {
        ...pin,
        name: 'TMS',
        direction: '输出',
        target: 'TMS',
        note: 'JTAG 模式选择信号。使用 SWD 时，此脚为双向 SWDIO。',
      }
    if (pin.num === 4 && pin.port === 'J2')
      return { ...pin, name: 'TCK', target: 'TCK', note: 'JTAG 时钟输出。使用 SWD 时，此脚为 SWCLK。' }
  }
  if (mode === '供电' && pin.id === 'J3-1') return { ...pin, target: 'J3-3 跳帽' }
  if (mode === '供电' && pin.id === 'J3-3')
    return {
      ...pin,
      target: 'J3-1 跳帽',
      note: '仅在使用探针供电且目标 I/O 与 VOUT 电压相同时连接。目标自供电时必须移除跳帽。',
    }
  return pin
}
