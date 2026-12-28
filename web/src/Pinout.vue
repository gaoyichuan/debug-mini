<script setup lang="ts">
import { t, type MessageKey } from './i18n'
import { computed, onDeactivated, ref, shallowRef } from 'vue'
import {
  Cable,
  Check,
  Copy,
  MousePointer2,
  MoveHorizontal,
  ArrowRight,
  ArrowLeft,
  ListChecks,
  TriangleAlert,
  ArrowUp,
  Activity,
} from 'lucide-vue-next'
import { type Reading } from './hid'
import { groups, guides, defaultGuide, describe, includesPin, type Guide, type Pin } from './pinout'

const props = defineProps<{ status?: Reading; busy: boolean; supported: boolean }>()
const emit = defineEmits<{ connect: []; toast: [message: MessageKey] }>()
const markings = ref(false)
const filter = shallowRef<Guide>()
const selected = shallowRef(groups[0].pins[1])
const hovered = shallowRef<Pin>()
onDeactivated(() => {
  hovered.value = undefined
})
const active = computed(() => hovered.value ?? selected.value)
const guide = computed(() =>
  filter.value && includesPin(filter.value, active.value) ? filter.value : defaultGuide(active.value),
)
const detail = computed(() => describe(active.value, filter.value?.label ?? ''))
const powered = computed(() => props.status?.en || props.status?.armed || props.status?.pending)
const displayGroups = groups.map((g) => ({
  ...g,
  rows: [0, 1].map((parity) => g.pins.filter((_, i) => i % 2 === parity)),
}))
const column = computed(() => Math.ceil(detail.value.num / 2))
const voltage = (mv: number) => (mv / 1000).toFixed(3) + ' V'
const rails = computed(() => {
  const s = props.status
  return [
    { id: 'J2-1', name: 'VTREF_DAP', reading: s?.adc ? voltage(s.vtref) : '—', valid: s?.dapRef },
    { id: 'J3-3', name: 'VREF_IO', reading: s?.adc ? voltage(s.vref) : '—', valid: s?.ioRef },
    { id: 'J3-1', name: 'VOUT', reading: s?.ina ? voltage(s.mv) : '—', valid: s?.en },
  ]
})
function chooseGuide(g?: Guide) {
  hovered.value = undefined
  filter.value = g
  if (g) selected.value = g.main[0]
}
function select(p: Pin) {
  hovered.value = undefined
  if (filter.value && !includesPin(filter.value, p)) filter.value = undefined
  selected.value = p
}
function chooseWire(p: Pin) {
  // Keep shared pins in the selected protocol (e.g. TMS/SWDIO, VREF).
  filter.value = guide.value
  select(p)
}
function name(p: Pin) {
  return markings.value ? p.mark : describe(p, filter.value?.label ?? '').name
}
function target(p: Pin) {
  return typeof p.target === 'string' ? p.target : t(p.target.key)
}
function isJumper(p: Pin) {
  return typeof p.target !== 'string' && (p.target.key === 'jumper1' || p.target.key === 'jumper3')
}
function guideName(g: Guide) {
  return g.label === 'supply' ? t('supply') : g.label
}
function arrow(p: Pin) {
  if (p.direction === 'input') return '←'
  if (p.direction === 'output' || p.direction === 'openDrain') return '→'
  if (p.direction === 'commonGround') return '—'
  if (p.direction === 'reserved') return ''
  return '↔'
}
const wires = computed(() => {
  const g = guide.value
  return [...g.main, ...g.optional].map((p, i) => {
    const pin =
      p.kind === 'gnd' && active.value.kind === 'gnd' && active.value.port === p.port ? active.value : p
    return { pin, ...describe(pin, g.label), optional: i >= g.main.length }
  })
})
const copied = ref(false)
async function copyList() {
  const text = [
    t('clipboardTitle', { name: guideName(guide.value) }),
    ...wires.value.map((w) =>
      [w.id, w.name, arrow(w), target(w), w.optional ? '(' + t('optional') + ')' : ''].join(' ').trim(),
    ),
    t(guide.value.tip),
  ].join('\n')
  try {
    await navigator.clipboard.writeText(text)
    copied.value = true
    window.setTimeout(() => (copied.value = false), 1400)
    emit('toast', 'copied')
  } catch {
    window.prompt(t('copyWiring'), text)
  }
}
</script>

<template>
  <div class="pinout">
    <div class="heading">
      <h1>{{ t('pinTitle') }}</h1>
      <p>{{ t('pinIntro') }}</p>
    </div>
    <div class="toolbar">
      <div class="filters" role="group" :aria-label="t('highlight')">
        <button :aria-pressed="!filter" @click="chooseGuide()">{{ t('all') }}</button>
        <button v-for="g in guides" :key="g.label" :aria-pressed="filter === g" @click="chooseGuide(g)">
          {{ guideName(g) }}
        </button>
      </div>
      <label class="silk"><input type="checkbox" v-model="markings" /><span />{{ t('markings') }}</label>
      <div class="compact-target">
        <strong>{{ detail.id }}</strong> {{ detail.name }} {{ arrow(detail) }} {{ target(detail) }}
      </div>
    </div>
    <div v-if="powered" class="safety powered" role="status">
      <TriangleAlert />{{ t('liveWarning') }}<a href="#control">{{ t('outputControl') }}</a>
    </div>
    <section class="diagram" :aria-label="t('diagram')">
      <div class="board-edge">
        <span class="side">{{ t('count30') }}<b>·</b> 2.54 mm</span>
        <span class="usb"><ArrowUp /> USB-C</span>
        <span class="first"><i /> {{ t('firstPin') }}</span>
      </div>
      <div class="headers" @pointerleave="hovered = undefined">
        <div
          class="header-bank"
          v-for="(g, bank) in displayGroups"
          :key="g.id"
          :style="{ '--cols': g.pins.length / 2 }"
        >
          <div class="bank-title">
            <span
              ><small>{{ [t('left'), t('center'), t('right')][bank] }}</small
              >{{ g.id }}</span
            >{{ g.title }}<span>2 × {{ g.pins.length / 2 }}</span>
          </div>
          <div class="contacts">
            <div v-for="(row, i) in g.rows" :key="i" class="pin-row">
              <button
                v-for="p in row"
                :key="p.id"
                :data-id="p.id"
                :data-kind="p.kind"
                :class="{
                  selected: selected === p,
                  preview: hovered === p,
                  firstpin: p.num === 1,
                  dim: filter && !includesPin(filter, p),
                  optional: filter?.optional.includes(p),
                }"
                :aria-pressed="selected === p"
                :aria-label="
                  p.id + ' ' + describe(p, filter?.label ?? '').name + ' · ' + t('label') + ' ' + p.mark
                "
                @pointerenter="
                  (e) => {
                    if (e.pointerType === 'mouse') hovered = p
                  }
                "
                @pointerleave="hovered = undefined"
                @focus="hovered = p"
                @blur="hovered = undefined"
                @click="select(p)"
              >
                <span class="label">{{ name(p) }}</span>
                <span class="pad">{{ p.num }}</span>
              </button>
            </div>
          </div>
        </div>
      </div>
      <div class="diagram-key">
        <span><i data-kind="power" />{{ t('supply') }}</span
        ><span><i data-kind="ref" />{{ t('reference') }}</span>
        <span><i data-kind="gnd" />{{ t('ground') }}</span
        ><span><i data-kind="dap" />{{ t('debug') }}</span> <span><i data-kind="uart" />UART</span
        ><span><i data-kind="aux" />AUX</span> <span><i data-kind="can" />CAN</span
        ><span><i data-kind="rs485" />RS485</span>
        <span class="row-hint">{{ t(filter?.optional.length ? 'dashed' : 'oddEven') }}</span>
      </div>
    </section>

    <div class="details">
      <section class="panel inspector">
        <div class="panel-head">
          <h2><MousePointer2 />{{ t('details') }}</h2>
          <span class="position"
            >{{ detail.port }} · {{ t(detail.num % 2 ? 'rowTop' : 'rowBottom') }} ·
            {{ t('column', { n: column }) }}</span
          >
        </div>
        <div class="identity" aria-live="polite">
          <strong>{{ detail.id }}</strong>
          <h3>{{ detail.name }}</h3>
          <span class="tag">{{ t(detail.direction) }}</span>
        </div>
        <div class="pin-net">
          <span
            >{{ t('label') }} <code>{{ detail.mark }}</code></span
          ><span
            >{{ t('net') }} <code>{{ detail.net }}</code></span
          >
        </div>
        <div class="connection-line">
          <span>{{ detail.name }}</span>
          <ArrowRight v-if="arrow(detail) === '→'" /><ArrowLeft v-else-if="arrow(detail) === '←'" />
          <MoveHorizontal v-else-if="arrow(detail) === '↔'" /><b v-else>—</b>
          <span
            >{{ isJumper(detail) || detail.direction === 'reserved' ? '' : t('target') + ' '
            }}{{ target(detail) }}</span
          >
        </div>
        <p class="pin-note">{{ t(detail.note) }}</p>
        <div class="readings">
          <div class="panel-head">
            <h2><Activity />{{ t('voltages') }}</h2>
            <button
              v-if="!status && supported"
              class="text-link"
              :disabled="busy"
              @click="emit('connect')"
            >
              <Cable />{{ t('connect') }}
            </button>
            <a v-else-if="status" href="#control" class="text-link">{{ t('outputControl') }} →</a>
            <span v-else>{{ t('offlineView') }}</span>
          </div>
          <div class="rail-grid">
            <div v-for="r in rails" :key="r.id">
              <label>{{ r.name }}</label>
              <code :class="{ live: r.valid }">{{ r.reading }}</code>
            </div>
          </div>
        </div>
      </section>

      <section class="panel guide">
        <div class="panel-head">
          <h2><ListChecks />{{ t('wireTitle', { name: guideName(guide) }) }}</h2>
          <button class="text-link" @click="copyList">
            <Check v-if="copied" /><Copy v-else />{{ t('copyWiring') }}
          </button>
        </div>
        <p class="hint">{{ t(guide.tip) }}</p>
        <div class="wire-row captions">
          <span>{{ t('pin') }}</span><span>{{ t('signal') }}</span
          ><span /><span>{{ t(guide.label === 'supply' ? 'destination' : 'target') }}</span
          ><span />
        </div>
        <button
          v-for="w in wires"
          :key="w.id"
          class="wire-row"
          :class="{ lit: w.id === active.id }"
          @click="chooseWire(w.pin)"
        >
          <code>{{ w.id }}</code><span>{{ w.name }}</span
          ><b>{{ arrow(w) }}</b
          ><span>{{ target(w) }}</span>
          <small v-if="w.optional">{{ t('optional') }}</small>
        </button>
      </section>
    </div>
    <div class="safety">
      <TriangleAlert />
      <span>{{ t('selfPowered') }}</span>
    </div>
  </div>
</template>

<style scoped src="./pinout.css"></style>
