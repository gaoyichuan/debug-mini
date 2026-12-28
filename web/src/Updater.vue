<script setup lang="ts">
import { t, language, errorMessage, UiError, type Message } from './i18n'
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
const error = ref<Message>()
const progress = ref(0)
const detail = ref<Message>()
const manual = ref(false)
const phase = ref<'ready' | 'prepare' | 'rom' | 'write' | 'return' | 'done'>('ready')
let image: Firmware | undefined
let serial: string | undefined
const target = computed(() => local.value ?? release.value)
const current = computed(() => props.info?.version && props.info.version === target.value?.version)
const idle = computed(() => phase.value === 'ready' || phase.value === 'done')
const notes = computed(() => {
  const r = release.value
  if (local.value) return local.value.name
  const note = language.value === 'en' ? r?.changelogEn || r?.changelog : r?.changelog || r?.changelogEn
  return note || t('useBin')
})
function reset() {
  phase.value = 'ready'
  emit('lock', false)
  error.value = undefined
  detail.value = undefined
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
    error.value = 'unavailable'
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
    if (file.size > 1048576) throw new UiError('tooLarge')
    local.value = firmware(await file.arrayBuffer(), file.name)
  } catch (e) {
    error.value = errorMessage(e)
  } finally {
    loading.value = false
  }
}
async function start() {
  const d = props.device
  serial = manual.value ? undefined : props.info?.serial
  if (!manual.value && (!d || !serial)) return
  error.value = undefined
  phase.value = 'prepare'
  emit('lock', true)
  detail.value = 'preparing'
  try {
    image = local.value ?? (await download(release.value!))
    if (!manual.value && d && serial) {
      detail.value = 'enteringRom'
      await enterRom(d, serial)
      await props.detach()
      await sleep(850)
    }
    phase.value = 'rom'
    detail.value = 'pickRom'
  } catch (e) {
    reset()
    error.value = errorMessage(e)
  }
}
async function reconnect(automatic: boolean) {
  error.value = undefined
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
      throw new UiError('checkVersion')
    }
    phase.value = 'done'
    emit('lock', false)
    manual.value = false
    detail.value = { key: 'rebooted', values: { version: props.info.version } }
  } catch (e) {
    error.value = errorMessage(e)
  }
}
const returning = ref(false)
async function program() {
  error.value = undefined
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
    detail.value = 'verified'
    returning.value = !!serial
    if (serial) await reconnect(true)
  } catch (e) {
    phase.value = 'rom'
    detail.value = 'repickRom'
    error.value = errorMessage(e)
  } finally {
    returning.value = false
  }
}
</script>
<template>
  <div class="sub-wrap">
    <div class="sub-head">
      <div>
        <h1>{{ t('updateFirmware') }}</h1>
        <p>{{ t('updateIntro') }}</p>
      </div>
      <button class="outline" :disabled="!idle || loading" @click="refresh">
        <RefreshCw :class="{ spin: loading }" />{{ t('checkUpdates') }}
      </button>
    </div>
    <section class="panel firmware">
      <div class="versions">
        <div>
          <span><CircuitBoard />{{ t('installed') }}</span
          ><strong>{{ info?.version ?? t(device ? 'legacy' : 'offline') }}</strong>
          <small>{{ info?.serial ?? t(device ? 'initialUpdate' : 'connectVersion') }}</small>
        </div>
        <ChevronRight />
        <div>
          <span><CloudDownload />{{ t(local ? 'localVersion' : 'onlineVersion') }}</span
          ><strong>{{ target?.version ?? '—' }}</strong>
          <small
            >{{ local?.name ?? release?.file ?? t('waitFirmware') }}
            {{
              target ? ' · ' + ((local?.data.length ?? release!.size) / 1024).toFixed(1) + ' KiB' : ''
            }}</small
          >
        </div>
      </div>
      <div class="update-content">
        <div v-if="idle">
          <div class="panel-head">
            <h2><HardDriveUpload />{{ t(local ? 'localFile' : 'releaseNotes') }}</h2>
            <span v-if="current && !local" class="tag good"><CheckCircle2 />{{ t('upToDate') }}</span>
            <a v-if="!local && release" class="text-link" :href="releaseUrl(release)" download
              ><Download />{{ t('downloadBin') }}</a
            >
          </div>
          <p>{{ notes }}</p>
          <div class="file-row">
            <input hidden type="file" ref="fileInput" accept=".bin" @change="pick" />
            <button class="outline" :disabled="loading" @click="fileInput?.click()">
              <FileUp />{{ t(local ? 'changeFile' : 'selectBin') }}
            </button>
            <button v-if="local" class="text-link" @click="useOnline">{{ t('useRelease') }}</button>
          </div>
        </div>
        <div v-else class="update-steps">
          <div class="panel-head">
            <h2>
              <LoaderCircle
                v-if="phase === 'write' || phase === 'prepare' || returning"
                class="spin"
              /><Cable v-else />{{ detail && t(detail) }}
            </h2>
            <code>{{ progress }}%</code>
          </div>
          <progress max="100" :value="progress"></progress>
          <p v-if="phase === 'rom'">
            {{ t('romPrompt') }}
          </p>
          <p v-else-if="phase === 'write'">{{ t('keepConnected') }}</p>
          <p v-else-if="phase === 'return'">{{ t('reconnectHint') }}</p>
        </div>
        <div v-if="error" role="alert" class="alert"><TriangleAlert />{{ t(error) }}</div>
        <div v-if="phase === 'done'" class="success"><CheckCircle2 />{{ detail && t(detail) }}</div>
        <div v-if="idle" class="advice">
          <TriangleAlert /><span>{{ t(manual ? 'recoveryAdvice' : 'upgradeAdvice') }}</span>
        </div>
      </div>
      <div class="update-actions">
        <template v-if="idle">
          <button v-if="!device" class="text-link" @click="toggleBoot">
            <RotateCcw />{{ t(manual ? 'standardUpdate' : 'recovery') }}
          </button>
          <button v-else-if="!info" class="text-link" @click="toggleBoot">{{ t('enterBoot') }}</button>
          <span v-else />
          <button
            v-if="!device && !manual"
            class="primary"
            :disabled="busy || !supported"
            @click="emit('connect')"
          >
            <Cable />{{ t('connect') }}
          </button>
          <button
            v-else
            class="primary"
            :disabled="!target || (!manual && !info) || loading || busy || !supported"
            @click="start"
          >
            <HardDriveUpload />{{ t(manual ? 'prepareRecovery' : current ? 'reinstall' : 'startUpdate') }}
          </button>
        </template>
        <template v-else-if="phase === 'rom'">
          <button class="text-link" @click="reset">{{ t('exitUpdate') }}</button>
          <button class="primary" @click="program"><Cable />{{ t('pickAndWrite') }}</button>
        </template>
        <template v-else-if="phase === 'return' && !returning">
          <button class="text-link" @click="reset">{{ t('later') }}</button>
          <button class="primary" @click="reconnect(false)">{{ t('reconnect') }}</button>
        </template>
        <button v-else disabled class="primary">
          <LoaderCircle class="spin" />{{ t('processing') }}
        </button>
      </div>
    </section>
  </div>
</template>
