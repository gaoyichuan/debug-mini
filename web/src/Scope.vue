<script setup lang="ts">
import { t } from './i18n'
import { computed, ref, shallowRef, watch } from 'vue'
import { Activity, Download, Pause, Play, ChartNoAxesCombined, ChevronDown } from 'lucide-vue-next'
import type { Reading } from './hid'

const props = defineProps<{ samples: Reading[]; status?: Reading }>()
const seconds = ref(30)
const frozen = shallowRef<Reading[] | null>(null)
const hover = ref<number>()
const channels = ref([true, true])
watch(
  () => !!props.status,
  () => {
    frozen.value = null
    hover.value = undefined
  },
)
const points = computed(() => {
  const list = frozen.value ?? props.samples
  const end = list.at(-1)?.uptime ?? 0
  return list.filter((row) => row.uptime >= end - seconds.value * 1000)
})
const end = computed(() => points.value.at(-1)?.uptime ?? 0)
const selected = computed(() => {
  const data = points.value
  if (!data.length) return props.status
  if (hover.value === undefined) return data.at(-1)
  const t = end.value - (1 - hover.value) * seconds.value * 1000
  return data.reduce((a, b) => (Math.abs(a.uptime - t) < Math.abs(b.uptime - t) ? a : b))
})
const scale = computed(() => Math.max(1, ...points.value.map((p) => Math.ceil(Math.abs(p.ua) / 1000))))
const x = (t: number) => 600 * (1 - (end.value - t) / 1000 / seconds.value)
const y = (v: number, a: boolean) => (a ? 78 - (v / (scale.value * 1000)) * 77 : 156 - (v / 5500) * 156)
function line(amps: boolean) {
  return points.value
    .map((p, i) => {
      const move = i === 0 || p.uptime - points.value[i - 1].uptime > 400
      return (move ? 'M' : 'L') + x(p.uptime).toFixed(1) + ' ' + y(amps ? p.ua : p.mv, amps).toFixed(2)
    })
    .join(' ')
}
const lines = computed(() => [line(false), line(true)])
function move(e: PointerEvent) {
  const box = (e.currentTarget as HTMLElement).getBoundingClientRect()
  hover.value = Math.max(0, Math.min(1, (e.clientX - box.left) / box.width))
}
function csv() {
  const contents = [
    'uptime_ms,vout_mv,current_ua,power_mw,vtref_mv,vref_io_mv,enabled,fault',
    ...points.value.map((r) => [r.uptime, r.mv, r.ua, r.mw, r.vtref, r.vref, +r.en, r.fault].join(',')),
  ]
  const a = document.createElement('a')
  a.href = URL.createObjectURL(new Blob([contents.join('\n')], { type: 'text/csv' }))
  a.download = 'debug-mini-' + Date.now() + '.csv'
  a.click()
  setTimeout(() => URL.revokeObjectURL(a.href), 1000)
}
</script>
<template>
  <section class="panel scope">
    <div class="panel-head">
      <h2><Activity />{{ t('monitoring') }}</h2>
      <div class="tools">
        <label class="time-select">
          <select v-model="seconds" :aria-label="t('timeWindow')">
            <option v-for="s in [10, 30, 60]" :value="s" :key="s">{{ s }} s</option></select
          ><ChevronDown />
        </label>
        <button
          class="square"
          :disabled="!samples.length"
          :title="t(frozen ? 'resume' : 'pause')"
          @click="frozen = frozen ? null : [...props.samples]"
        >
          <Play v-if="frozen" /><Pause v-else />
        </button>
        <button class="square" :disabled="!samples.length" :title="t('exportCsv')" @click="csv">
          <Download />
        </button>
      </div>
    </div>
    <div class="meters">
      <div v-for="(label, i) in [t('voltage'), t('current'), t('power')]" :key="i">
        <button
          v-if="i < 2"
          :class="['legend', { muted: !channels[i] }]"
          :aria-pressed="channels[i]"
          :title="t('toggleTrace', { signal: label })"
          @click="channels[i] = !channels[i]"
        >
          <i :class="i === 0 ? 'orange' : 'blue'" />{{ label }}
        </button>
        <span v-else class="legend"><i class="gray" />{{ label }}</span>
        <div class="measurement">
          <strong>{{
            selected?.ina
              ? [
                  (selected.mv / 1000).toFixed(3),
                  (selected.ua / 1000).toFixed(2),
                  selected.mw.toFixed(2),
                ][i]
              : '—'
          }}</strong><span>{{ ['V', 'mA', 'mW'][i] }}</span>
        </div>
      </div>
    </div>
    <div class="plot" @pointermove="move" @pointerleave="hover = undefined">
      <template v-for="i in 5" :key="i">
        <span class="y-axis left" :style="{ top: (i - 1) * 25 + '%' }">{{
          (((5 - i) * 5.5) / 4).toFixed(1)
        }}</span>
        <span class="y-axis right" :style="{ top: (i - 1) * 25 + '%' }">{{
          (((3 - i) * scale) / 2).toFixed(1)
        }}</span>
      </template>
      <svg viewBox="0 0 600 156" preserveAspectRatio="none" class="trace">
        <path
          v-for="(line, i) in lines"
          v-show="channels[i]"
          :key="i"
          :d="line"
          :stroke="i ? 'var(--blue)' : 'var(--accent)'"
          stroke-width="2"
          stroke-linejoin="round"
          vector-effect="non-scaling-stroke"
          fill="none"
        />
        <line
          v-if="hover !== undefined && selected"
          :x1="x(selected.uptime)"
          y1="0"
          :x2="x(selected.uptime)"
          y2="156"
          stroke="var(--dim)"
          stroke-dasharray="3 3"
        />
      </svg>
      <div v-if="!points.length" class="plot-empty"><ChartNoAxesCombined />{{ t('noSamples') }}</div>
      <div v-else-if="frozen || hover !== undefined" class="plot-note">
        {{ frozen ? t('paused') + ' · ' : '' }}{{ selected?.uptime }} ms
      </div>
      <div class="x-axis">
        <span v-for="i in 6" :key="i">{{ i === 6 ? '0 s' : '−' + ((6 - i) * seconds) / 5 + ' s' }}</span>
      </div>
    </div>
    <div class="reference">
      <span
        >VTREF_DAP <b>{{ status?.adc ? (status.vtref / 1000).toFixed(3) : '—' }} V</b></span
      >
      <span
        >VREF_IO <b>{{ status?.adc ? (status.vref / 1000).toFixed(3) : '—' }} V</b></span
      >
    </div>
  </section>
</template>
