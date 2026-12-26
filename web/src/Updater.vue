<script setup lang="ts">
import { computed, onMounted, ref, shallowRef } from 'vue'
import {
  Cable,
  CheckCircle2,
  ChevronRight,
  CircuitBoard,
  CloudDownload,
  Download,
  FileUp,
  HardDriveUpload,
  LoaderCircle,
  RefreshCw,
  TriangleAlert,
  RotateCcw,
} from 'lucide-vue-next'
import { choose, enterRom, matches, romFilter, sleep, type Info, type Reading } from './hid'
import { download, firmware, flash, latest, releaseUrl, type Firmware, type Release } from './isp'

const props = defineProps<{
  device?: HIDDevice
  status?: Reading
  info: Info | null
  busy: boolean
  supported: boolean
  attach: (d: HIDDevice, expected?: string) => Promise<Info | null>
  detach: () => Promise<void>
}>()
const emit = defineEmits<{ connect: []; lock: [v: boolean] }>()
const release = ref<Release>()
const local = shallowRef<Firmware>()
const fileInput = ref<HTMLInputElement>()
const loading = ref(false)
const error = ref('')
const progress = ref(0)
const detail = ref('')
const manual = ref(false)
const phase = ref<'ready' | 'prepare' | 'rom' | 'write' | 'return' | 'done'>('ready')
let image: Firmware | undefined
let serial: string | undefined
const target = computed(() => local.value ?? release.value)
const current = computed(() => props.info?.version && props.info.version === target.value?.version)
const idle = computed(() => phase.value === 'ready' || phase.value === 'done')
function explain(e: unknown) {
  error.value =
    e instanceof DOMException
      ? 'USB 访问失败。请检查设备连接、权限及其他程序占用情况。'
      : e instanceof Error
        ? e.message
        : '操作失败，请重试'
}
function reset() {
  phase.value = 'ready'
  emit('lock', false)
  error.value = ''
  detail.value = ''
  progress.value = 0
}
function useOnline() {
  local.value = undefined
  reset()
}
async function toggleBoot() {
  if (props.device) await props.detach()
  manual.value = !manual.value
  reset()
}
async function refresh() {
  reset()
  loading.value = true
  try {
    release.value = await latest()
  } catch {
    release.value = undefined
    error.value = '在线版本暂不可用，可以直接选择本地 BIN 文件。'
  } finally {
    loading.value = false
  }
}
onMounted(refresh)
async function pick() {
  const input = fileInput.value!
  const file = input.files?.[0]
  if (!file) return
  input.value = ''
  reset()
  loading.value = true
  try {
    if (file.size > 1048576) throw new Error('请选择小于 1 MiB 的固件文件')
    local.value = firmware(await file.arrayBuffer(), file.name)
  } catch (e) {
    explain(e)
  } finally {
    loading.value = false
  }
}
async function start() {
  const d = props.device
  serial = manual.value ? undefined : props.info?.serial
  if (!manual.value && (!d || !serial)) return
  error.value = ''
  phase.value = 'prepare'
  emit('lock', true)
  detail.value = '准备固件'
  try {
    image = local.value ?? (await download(release.value!))
    if (!manual.value && d && serial) {
      detail.value = '设备正在关闭输出并进入升级模式'
      await enterRom(d, serial)
      await props.detach()
      await sleep(850)
    }
    phase.value = 'rom'
    detail.value = '请选择 Boot ROM Open'
  } catch (e) {
    reset()
    explain(e)
  }
}
async function reconnect(automatic: boolean) {
  error.value = ''
  try {
    if (automatic && serial) {
      for (let i = 0; i < 20; i++) {
        await sleep(300)
        const apps = (await navigator.hid.getDevices()).filter((d) => matches(d))
        if (apps.length > 1) break
        if (!apps.length) continue
        try {
          await props.attach(apps[0], serial)
          break
        } catch {
          continue
        }
      }
      await sleep(0)
    } else {
      const d = await choose()
      if (!d) return
      await props.attach(d, serial)
      await sleep(0)
    }
    if (!props.device) return
    if (!props.info || props.info.version !== image?.version) {
      await props.detach()
      throw new Error('已完成写入，未能确认运行版本，请重新连接检查。')
    }
    phase.value = 'done'
    emit('lock', false)
    manual.value = false
    detail.value = '设备已重启，运行版本 ' + props.info.version
  } catch (e) {
    explain(e)
  }
}
const returning = ref(false)
async function program() {
  error.value = ''
  try {
    const d = await choose(romFilter)
    if (!d || !image) return
    phase.value = 'write'
    await flash(d, image, (p, s) => {
      progress.value = Math.round(p)
      detail.value = s
    })
    phase.value = 'return'
    progress.value = 100
    detail.value = '固件已写入并校验，等待重新连接'
    returning.value = !!serial
    if (serial) await reconnect(true)
  } catch (e) {
    phase.value = 'rom'
    detail.value = '请重新选择 Boot ROM Open'
    explain(e)
  } finally {
    returning.value = false
  }
}
</script>
<template>
  <div class="sub-wrap">
    <div class="sub-head">
      <div>
        <h1>固件升级</h1>
        <p>从发布站点获取版本，或选择本地固件，通过 USB 更新设备。</p>
      </div>
      <button class="outline" :disabled="!idle || loading" @click="refresh">
        <RefreshCw :class="{ spin: loading }" />检查更新
      </button>
    </div>
    <section class="panel firmware">
      <div class="versions">
        <div>
          <span><CircuitBoard />当前固件</span
          ><strong>{{ info?.version ?? (device ? '旧版固件' : '未连接') }}</strong>
          <small>{{
            info?.serial ?? (device ? '请用 CLI 或 BOOT 模式完成首次更新' : '连接 Debug Mini 后读取版本')
          }}</small>
        </div>
        <ChevronRight />
        <div>
          <span><CloudDownload />{{ local ? '本地版本' : '在线版本' }}</span
          ><strong>{{ target?.version ?? '—' }}</strong>
          <small
            >{{ local?.name ?? release?.file ?? '等待固件' }}
            {{
              target ? ' · ' + ((local?.data.length ?? release!.size) / 1024).toFixed(1) + ' KiB' : ''
            }}</small
          >
        </div>
      </div>
      <div class="update-content">
        <div v-if="idle">
          <div class="panel-head">
            <h2><HardDriveUpload />{{ local ? '本地固件' : '版本说明' }}</h2>
            <span v-if="current && !local" class="tag good"><CheckCircle2 />已是当前版本</span>
            <a v-if="!local && release" class="text-link" :href="releaseUrl(release)" download
              ><Download />下载 BIN</a
            >
          </div>
          <p>{{ local ? local.name : release?.changelog || '可选择本地 .bin 文件进行更新。' }}</p>
          <div class="file-row">
            <input hidden type="file" ref="fileInput" accept=".bin" @change="pick" />
            <button class="outline" :disabled="loading" @click="fileInput?.click()">
              <FileUp />{{ local ? '更换文件' : '选择本地 BIN' }}
            </button>
            <button v-if="local" class="text-link" @click="useOnline">使用在线版本</button>
          </div>
        </div>
        <div v-else class="update-steps">
          <div class="panel-head">
            <h2>
              <LoaderCircle
                v-if="phase === 'write' || phase === 'prepare' || returning"
                class="spin"
              /><Cable v-else />{{ detail }}
            </h2>
            <code>{{ progress }}%</code>
          </div>
          <progress max="100" :value="progress"></progress>
          <p v-if="phase === 'rom'">
            升级模式使用独立的 USB 设备。点击下方按钮，在浏览器中选择 Boot ROM Open
            并授权，随后自动写入和校验。
          </p>
          <p v-else-if="phase === 'write'">正在通过 USB 更新设备，请勿拔线或关闭页面。</p>
          <p v-else-if="phase === 'return'">如浏览器未自动恢复连接，请重新选择 Debug Mini 以读取版本。</p>
        </div>
        <div v-if="error" role="alert" class="alert"><TriangleAlert />{{ error }}</div>
        <div v-if="phase === 'done'" class="success"><CheckCircle2 />{{ detail }}</div>
        <div v-if="idle" class="advice">
          <TriangleAlert /><span>{{
            manual
              ? '按住 BOOT 插入 USB，松开后仅保留一个待更新的 Boot ROM Open。ROM 无序列号，务必选对设备。'
              : '请停止串口传输、调试和 CAN。升级时设备自动关闭输出，重启后按 SW2 档位供电。'
          }}</span>
        </div>
      </div>
      <div class="update-actions">
        <template v-if="idle">
          <button v-if="!device" class="text-link" @click="toggleBoot">
            <RotateCcw />{{ manual ? '返回常规升级' : 'BOOT 恢复模式' }}
          </button>
          <button v-else-if="!info" class="text-link" @click="toggleBoot">断开并使用 BOOT 模式</button>
          <span v-else />
          <button
            v-if="!device && !manual"
            class="primary"
            :disabled="busy || !supported"
            @click="emit('connect')"
          >
            <Cable />连接设备
          </button>
          <button
            v-else
            class="primary"
            :disabled="!target || (!manual && !info) || loading || busy || !supported"
            @click="start"
          >
            <HardDriveUpload />{{ manual ? '准备恢复' : current ? '重新安装' : '开始升级' }}
          </button>
        </template>
        <template v-else-if="phase === 'rom'">
          <button class="text-link" @click="reset">退出升级流程</button>
          <button class="primary" @click="program"><Cable />选择 ROM 并写入</button>
        </template>
        <template v-else-if="phase === 'return' && !returning">
          <button class="text-link" @click="reset">稍后检查</button>
          <button class="primary" @click="reconnect(false)">重新连接</button>
        </template>
        <button v-else disabled class="primary"><LoaderCircle class="spin" />处理中</button>
      </div>
    </section>
  </div>
</template>
