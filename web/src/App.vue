<script setup lang="ts">
import { computed, onMounted, onUnmounted, ref, shallowRef } from 'vue'
import {
  Cable,
  CircleHelp,
  Copy,
  Check,
  Cpu,
  CircuitBoard,
  HardDriveUpload,
  LayoutDashboard,
  X,
  Unplug,
  TriangleAlert,
  SquareTerminal,
  Moon,
  Sun,
  LoaderCircle,
  WifiOff,
  CheckCircle2,
} from 'lucide-vue-next'
import DeviceArt from './DeviceArt.vue'
import Pinout from './Pinout.vue'
import Scope from './Scope.vue'
import Power from './Power.vue'
import Updater from './Updater.vue'
import CliPage from './CliPage.vue'
import {
  canStates,
  choose,
  enable,
  matches,
  off,
  readInfo,
  snapshot,
  status,
  product,
  type Info,
  type Reading,
} from './hid'

const tabs = [
  { key: 'control', title: '设备控制', icon: LayoutDashboard },
  { key: 'pinout', title: '引脚图', icon: CircuitBoard },
  { key: 'firmware', title: '固件升级', icon: HardDriveUpload },
  { key: 'cli', title: '命令行', icon: SquareTerminal },
]
function currentTab() {
  return tabs.find((t) => t.key === location.hash.slice(1))?.key ?? 'control'
}
const tab = ref(currentTab())
const secure = window.isSecureContext
const supported = secure && 'hid' in navigator
const device = shallowRef<HIDDevice>()
const info = ref<Info | null>(null)
const reading = shallowRef<Reading>()
const samples = shallowRef<Reading[]>([])
const busy = ref(false)
const locked = ref(false)
const notice = ref('')
const message = ref('')
const copied = ref(false)
const help = ref<HTMLDialogElement>()
const dark = ref(false)
let timer = 0,
  tick = 0,
  lastReport = 0

function hash() {
  tab.value = locked.value ? 'firmware' : currentTab()
  notice.value = ''
}
function theme() {
  dark.value = !dark.value
  try {
    localStorage.setItem('mini-theme', dark.value ? 'dark' : 'light')
  } catch {}
}
function toast(s: string) {
  message.value = s
  clearTimeout(timer)
  timer = window.setTimeout(() => (message.value = ''), 3000)
}
async function copy() {
  try {
    await navigator.clipboard.writeText(info.value!.serial)
    copied.value = true
    setTimeout(() => (copied.value = false), 1600)
  } catch {
    notice.value = '无法复制，请手动选择序列号'
  }
}
function report(st: Reading) {
  if (reading.value && st.uptime < reading.value.uptime) samples.value = []
  reading.value = st
  lastReport = Date.now()
}
function input(e: HIDInputReportEvent) {
  if (e.device !== device.value || e.reportId !== 0) return
  try {
    const r = status(e.data)
    report(r)
    samples.value = [...samples.value.slice(-599), r]
  } catch {
    notice.value = '收到无法识别的 HID 报文，请重新连接'
  }
}
function clear() {
  device.value?.removeEventListener('inputreport', input)
  device.value = undefined
  info.value = null
  reading.value = undefined
  samples.value = []
}
async function disconnect() {
  const d = device.value
  clear()
  if (d?.opened) await d.close().catch(() => {})
}
function unplug(e: HIDConnectionEvent) {
  if (device.value && (e.device === device.value || !device.value.opened)) {
    clear()
    if (!locked.value) notice.value = '设备连接已断开'
  }
}
async function attach(d: HIDDevice, expected?: string) {
  if (!matches(d) || !d.productName.startsWith(product)) throw new Error('请选择 Debug Mini 控制接口')
  await d.open()
  try {
    const r = await snapshot(d)
    const id = await readInfo(d)
    if (expected && id?.serial !== expected) throw new Error('设备序列号不一致')
    info.value = id
    device.value = d
    report(r)
    d.addEventListener('inputreport', input)
    notice.value = ''
    return id
  } catch (error) {
    await d.close().catch(() => {})
    throw error
  }
}
function describe(error: unknown) {
  if (error instanceof DOMException) return 'USB 通信失败，请检查权限、数据线及其他程序占用情况'
  return error instanceof Error ? error.message : String(error)
}
async function action(fn: () => Promise<void>) {
  if (busy.value || locked.value) return
  busy.value = true
  notice.value = ''
  try {
    await fn()
  } catch (err) {
    notice.value = describe(err)
  } finally {
    busy.value = false
  }
}
function connect() {
  return action(async () => {
    const d = await choose()
    if (d) await attach(d)
  })
}
function power(mv: number, mode: number) {
  action(async () => {
    const d = device.value!
    const st = await enable(d, mode, mv)
    if (device.value === d) {
      report(st)
      toast(st.pending ? '已关断，放电后自动启动' : '输出已稳定')
    }
  })
}
function stop() {
  action(async () => {
    const d = device.value!
    const st = await off(d)
    if (device.value === d) {
      report(st)
      toast('输出已关闭，请留意残压')
    }
  })
}
function lock(v: boolean) {
  locked.value = v
  if (v) {
    notice.value = ''
    tab.value = 'firmware'
  }
}
const uptime = computed(() => {
  const t = Math.floor((reading.value?.uptime ?? 0) / 1000)
  return [Math.floor(t / 3600), Math.floor(t / 60) % 60, t % 60]
    .map((i) => String(i).padStart(2, '0'))
    .join(':')
})
const stats = computed(() => {
  const r = reading.value
  return [
    ['CPU', r ? r.cpu / 1e6 + ' MHz' : '—'],
    ['DAP', r ? (r.dap ? '已启用' : r.dapRef ? '就绪' : '无参考电压') : '—'],
    ['UART / AUX', r ? (r.ioRef ? '参考有效' : '无参考电压') : '—'],
    ['CAN-FD', r ? (r.canFault ? '故障 ' + r.canFault : canStates[r.can]) : '—'],
    ['CAN TX / RX', r ? r.tx + ' / ' + r.rx : '—'],
  ]
})
function beforeUnload(e: BeforeUnloadEvent) {
  if (locked.value) {
    e.preventDefault()
    e.returnValue = true
  }
}
onMounted(() => {
  try {
    dark.value = localStorage.getItem('mini-theme') === 'dark'
  } catch {}
  window.addEventListener('hashchange', hash)
  window.addEventListener('beforeunload', beforeUnload)
  if (supported) navigator.hid.addEventListener('disconnect', unplug)
  tick = window.setInterval(() => {
    if (
      device.value &&
      !locked.value &&
      !busy.value &&
      Date.now() - lastReport > 3500 &&
      !document.hidden
    ) {
      notice.value = '遥测已中断，请重新连接并确认输出状态'
      disconnect()
    }
  }, 1000)
})
onUnmounted(() => {
  clearTimeout(timer)
  clearInterval(tick)
  window.removeEventListener('hashchange', hash)
  window.removeEventListener('beforeunload', beforeUnload)
  if (supported) navigator.hid.removeEventListener('disconnect', unplug)
  disconnect()
})
</script>
<template>
  <div class="app" :class="{ dark }">
    <header class="top">
      <div class="wrap bar">
        <a href="#control" class="brand"><img src="/mini.svg" alt="" width="32" />Debug Mini</a>
        <nav>
          <a
            v-for="t in tabs"
            :key="t.key"
            :href="'#' + t.key"
            :class="{ active: tab === t.key, locked }"
            :aria-current="tab === t.key ? 'page' : undefined"
            ><component :is="t.icon" />{{ t.title }}</a
          >
        </nav>
        <div class="tools">
          <button class="help-btn" @click="help?.showModal()"><CircleHelp /><span>使用帮助</span></button
          ><span class="divider" /><button class="plain" aria-label="切换主题" @click="theme">
            <Sun v-if="dark" /><Moon v-else />
          </button>
        </div>
      </div>
    </header>
    <main class="wrap">
      <div v-if="!supported && tab !== 'pinout'" class="alert">
        <WifiOff />{{
          !secure
            ? 'WebHID 需要 HTTPS 或 localhost，请通过静态服务器访问。'
            : '此浏览器不支持 WebHID，请使用桌面 Chrome、Edge 或命令行。'
        }}
      </div>
      <div v-if="notice" class="alert" role="alert">
        <TriangleAlert />{{ notice
        }}<button class="plain" aria-label="关闭提示" @click="notice = ''"><X /></button>
      </div>
      <template v-if="tab === 'control'">
        <div class="hero">
          <div class="device-copy">
            <div class="connection" :class="{ online: device }">
              <i />{{ device ? '已连接' : '未连接' }} <span /> USB HID
              <template v-if="device"><span /> {{ uptime }}</template>
            </div>
            <h1>
              Debug Mini <small v-if="info">v{{ info.version }}</small>
            </h1>
            <div class="id-line" v-if="info">
              <code>SN&nbsp; {{ info.serial }}</code
              ><button class="plain" title="复制序列号" @click="copy">
                <Check v-if="copied" /><Copy v-else />
              </button>
            </div>
            <p v-else-if="device">当前固件未提供 INFO，仍可监测和控制输出。</p>
            <p v-else>接入 USB 数据线，在浏览器中选择 <span class="nowrap">Debug Mini</span>。</p>
            <button
              v-if="!device"
              class="primary connect"
              @click="connect"
              :disabled="busy || !supported"
            >
              <LoaderCircle v-if="busy" class="spin" /><Cable v-else />{{
                busy ? '正在连接' : '连接设备'
              }}
            </button>
            <button v-else class="disconnect" @click="disconnect" :disabled="busy">
              <Unplug />断开连接
            </button>
          </div>
          <div class="grid-art"><i /><i /><i /><i /></div>
          <a class="art-link" href="#pinout" title="查看引脚接线图" aria-label="查看引脚接线图">
            <DeviceArt :status="reading" />
          </a>
        </div>
        <div class="dashboard">
          <Scope :status="reading" :samples="samples" />
          <Power :status="reading" :busy="busy" @power="power" @off="stop" />
        </div>
        <section class="panel interfaces">
          <h2><Cpu />接口状态</h2>
          <div v-for="[k, v] in stats" :key="k">
            <span>{{ k }}</span><b>{{ v }}</b>
          </div>
        </section>
      </template>
      <Updater
        v-else-if="tab === 'firmware'"
        :device="device"
        :status="reading"
        :info="info"
        :busy="busy"
        :supported="supported"
        :attach="attach"
        :detach="disconnect"
        @connect="connect"
        @lock="lock"
      />
      <CliPage v-else-if="tab === 'cli'" :info="info" />
      <KeepAlive>
        <Pinout
          v-if="tab === 'pinout'"
          :status="reading"
          :busy="busy"
          :supported="supported"
          @connect="connect"
          @toast="toast"
        />
      </KeepAlive>
    </main>
    <footer class="wrap">
      <span>Debug Mini <b>·</b> Rev2651</span><span>WebHID <b>·</b> 数据仅在本机处理</span>
    </footer>
    <div v-if="message" class="toast" role="status"><CheckCircle2 />{{ message }}</div>
    <dialog ref="help" @click.self="help?.close()">
      <div class="dialog-body">
        <div class="panel-head">
          <h2><CircleHelp />使用帮助</h2>
          <button class="plain" @click="help?.close()" aria-label="关闭"><X /></button>
        </div>
        <h3>连接设备</h3>
        <p>
          使用桌面版 Chrome 或 Edge，通过 HTTPS 或 localhost 访问。接入 USB 数据线，点击「连接设备」，选择
          Debug Mini。Linux 需要 <a href="./70-debug-mini.rules" download>应用规则</a> 和
          <a href="./70-debug-mini-isp.rules" download>升级规则</a>，安装到 /etc/udev/rules.d/
          后重载并重新插拔。
        </p>
        <h3>控制输出</h3>
        <p>
          3V3 和 5V 档上电自动输出。若需默认关闭，请在接入前拨至 ADJ。独立供电的目标应断开
          VOUT。关闭网页后仍保持输出。固定档互切和 ADJ 在线改压时保持供电，拨入 ADJ 后关闭输出。
        </p>
        <h3>更新固件</h3>
        <p>
          移除负载并选 ADJ，关闭调试器、串口和 CAN 客户端。仅保留一台待升级设备。升级时需再次选择 Boot ROM
          Open，校验完成前不要拔线。旧固件可使用 CLI 或按住 BOOT 接入后选择恢复模式。
        </p>
      </div>
    </dialog>
  </div>
</template>
