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
import { t, language, setLanguage, errorMessage, UiError, type Message, type MessageKey } from './i18n'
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
  { key: 'control', icon: LayoutDashboard },
  { key: 'pinout', icon: CircuitBoard },
  { key: 'firmware', icon: HardDriveUpload },
  { key: 'cli', icon: SquareTerminal },
] as const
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
const notice = ref<Message>()
const message = ref<MessageKey>()
const copied = ref(false)
const help = ref<HTMLDialogElement>()
const dark = ref(false)
let timer = 0,
  tick = 0,
  lastReport = 0

function hash() {
  tab.value = locked.value ? 'firmware' : currentTab()
  notice.value = undefined
}
function theme() {
  dark.value = !dark.value
  try {
    localStorage.setItem('mini-theme', dark.value ? 'dark' : 'light')
  } catch {}
}
function toast(s: MessageKey) {
  message.value = s
  clearTimeout(timer)
  timer = window.setTimeout(() => (message.value = undefined), 3000)
}
async function copy() {
  try {
    await navigator.clipboard.writeText(info.value!.serial)
    copied.value = true
    setTimeout(() => (copied.value = false), 1600)
  } catch {
    notice.value = 'copySerialFailed'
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
    notice.value = 'unexpectedHid'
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
    if (!locked.value) notice.value = 'disconnected'
  }
}
async function attach(d: HIDDevice, expected?: string) {
  if (!matches(d) || !d.productName.startsWith(product)) throw new UiError('pickMini')
  await d.open()
  try {
    const r = await snapshot(d)
    const id = await readInfo(d)
    if (expected && id?.serial !== expected) throw new UiError('serialMismatch')
    info.value = id
    device.value = d
    report(r)
    d.addEventListener('inputreport', input)
    notice.value = undefined
    return id
  } catch (error) {
    await d.close().catch(() => {})
    throw error
  }
}
async function action(fn: () => Promise<void>) {
  if (busy.value || locked.value) return
  busy.value = true
  notice.value = undefined
  try {
    await fn()
  } catch (err) {
    notice.value = errorMessage(err)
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
      toast(st.pending ? 'autoStart' : 'stable')
    }
  })
}
function stop() {
  action(async () => {
    const d = device.value!
    const st = await off(d)
    if (device.value === d) {
      report(st)
      toast('stopped')
    }
  })
}
function lock(v: boolean) {
  locked.value = v
  if (v) {
    notice.value = undefined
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
    ['DAP', r ? (r.dap ? t('enabled') : r.dapRef ? t('ready') : t('noRef')) : '—'],
    ['UART / AUX', r ? (r.ioRef ? t('refValid') : t('noRef')) : '—'],
    [
      'CAN-FD',
      r ? (r.canFault ? t('canFault', { code: r.canFault }) : t(canStates[r.can] ?? 'invalid')) : '—',
    ],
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
      notice.value = 'lost'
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
        <nav :aria-label="t('navigation')">
          <a
            v-for="item in tabs"
            :key="item.key"
            :href="'#' + item.key"
            :class="{ active: tab === item.key, locked }"
            :aria-current="tab === item.key ? 'page' : undefined"
            ><component :is="item.icon" />{{ t(item.key) }}</a
          >
        </nav>
        <div class="tools">
          <div class="languages" role="group" :aria-label="t('language')">
            <button
              lang="en"
              aria-label="English"
              :aria-pressed="language === 'en'"
              @click="setLanguage('en')"
            >
              EN
            </button>
            <button
              lang="zh-CN"
              aria-label="简体中文"
              :aria-pressed="language === 'zh-CN'"
              @click="setLanguage('zh-CN')"
            >
              中文
            </button>
          </div>
          <span class="divider" />
          <button class="help-btn" :aria-label="t('help')" @click="help?.showModal()">
            <CircleHelp /><span>{{ t('help') }}</span>
          </button>
          <button class="plain" :aria-label="t('theme')" @click="theme">
            <Sun v-if="dark" /><Moon v-else />
          </button>
        </div>
      </div>
    </header>
    <main class="wrap">
      <div v-if="!supported && tab !== 'pinout'" class="alert">
        <WifiOff />{{ t(!secure ? 'secureOrigin' : 'unsupported') }}
      </div>
      <div v-if="notice" class="alert" role="alert">
        <TriangleAlert />{{ t(notice)
        }}<button class="plain" :aria-label="t('dismiss')" @click="notice = undefined"><X /></button>
      </div>
      <template v-if="tab === 'control'">
        <div class="hero">
          <div class="device-copy">
            <div class="connection" :class="{ online: device }">
              <i />{{ t(device ? 'connected' : 'offline') }} <span /> USB HID
              <template v-if="device"><span /> {{ uptime }}</template>
            </div>
            <h1>
              Debug Mini <small v-if="info">v{{ info.version }}</small>
            </h1>
            <div class="id-line" v-if="info">
              <code>SN&nbsp; {{ info.serial }}</code
              ><button class="plain" :title="t('copySerial')" @click="copy">
                <Check v-if="copied" /><Copy v-else />
              </button>
            </div>
            <p v-else-if="device">{{ t('noInfo') }}</p>
            <p v-else>{{ t('connectHint') }}</p>
            <button
              v-if="!device"
              class="primary connect"
              @click="connect"
              :disabled="busy || !supported"
            >
              <LoaderCircle v-if="busy" class="spin" /><Cable v-else />{{
                t(busy ? 'connecting' : 'connect')
              }}
            </button>
            <button v-else class="disconnect" @click="disconnect" :disabled="busy">
              <Unplug />{{ t('disconnect') }}
            </button>
          </div>
          <div class="grid-art"><i /><i /><i /><i /></div>
          <a class="art-link" href="#pinout" :title="t('viewPinout')" :aria-label="t('viewPinout')">
            <DeviceArt :status="reading" />
          </a>
        </div>
        <div class="dashboard">
          <Scope :status="reading" :samples="samples" />
          <Power :status="reading" :busy="busy" @power="power" @off="stop" />
        </div>
        <section class="panel interfaces">
          <h2><Cpu />{{ t('interfaces') }}</h2>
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
      <span>Debug Mini <b>·</b> Rev2651</span><span>WebHID <b>·</b> {{ t('privacy') }}</span>
    </footer>
    <div v-if="message" class="toast" role="status"><CheckCircle2 />{{ t(message) }}</div>
    <dialog ref="help" @click.self="help?.close()">
      <div class="dialog-body">
        <div class="panel-head">
          <h2><CircleHelp />{{ t('help') }}</h2>
          <button class="plain" @click="help?.close()" :aria-label="t('close')"><X /></button>
        </div>
        <h3>{{ t('connect') }}</h3>
        <p>{{ t('helpConnection') }}</p>
        <p class="rule-links">
          <a href="./70-debug-mini.rules" download>{{ t('appRule') }}</a>
          <a href="./70-debug-mini-isp.rules" download>{{ t('romRule') }}</a>
        </p>
        <h3>{{ t('outputControl') }}</h3>
        <p>{{ t('helpOutput') }}</p>
        <h3>{{ t('updateFirmware') }}</h3>
        <p>{{ t('helpUpdate') }}</p>
      </div>
    </dialog>
  </div>
</template>
