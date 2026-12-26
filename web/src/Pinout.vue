<script setup lang="ts">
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
const emit = defineEmits<{ connect: []; toast: [message: string] }>()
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
function arrow(p: Pin) {
  if (p.direction === '输入') return '←'
  if (p.direction === '输出' || p.direction === '开漏') return '→'
  if (p.direction === '共地') return '—'
  if (p.direction === '预留') return ''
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
    'Debug Mini · ' + guide.value.label + ' 接线（左侧为探针）',
    ...wires.value.map((w) =>
      [w.id, w.name, arrow(w), w.target, w.optional ? '（可选）' : ''].join(' ').trim(),
    ),
    guide.value.tip,
  ].join('\n')
  try {
    await navigator.clipboard.writeText(text)
    copied.value = true
    window.setTimeout(() => (copied.value = false), 1400)
    emit('toast', '已复制接线清单')
  } catch {
    window.prompt('复制接线清单', text)
  }
}
</script>

<template>
  <div class="pinout">
    <div class="heading">
      <h1>引脚接线图</h1>
      <p>顶盖朝上，USB-C 在上方，排针朝向自己。点击引脚查看接法，断电后再接线。</p>
    </div>
    <div class="toolbar">
      <div class="filters" role="group" aria-label="高亮接线方案">
        <button :aria-pressed="!filter" @click="chooseGuide()">全部</button>
        <button v-for="g in guides" :key="g.label" :aria-pressed="filter === g" @click="chooseGuide(g)">
          {{ g.label }}
        </button>
      </div>
      <label class="silk"><input type="checkbox" v-model="markings" /><span />外壳丝印</label>
      <div class="compact-target">
        <strong>{{ detail.id }}</strong> {{ detail.name }} {{ arrow(detail) }} {{ detail.target }}
      </div>
    </div>
    <div v-if="powered" class="safety powered" role="status">
      <TriangleAlert />VOUT 已开启或正在启动，接线前请先关闭输出。<a href="#control">输出控制</a>
    </div>
    <section class="diagram" aria-label="30 针排针位置图">
      <div class="board-edge">
        <span class="side">30 针<b>·</b> 2.54 mm</span>
        <span class="usb"><ArrowUp /> USB-C</span>
        <span class="first"><i /> 1 脚在各组左上角</span>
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
              ><small>{{ ['左', '中', '右'][bank] }}</small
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
                :aria-label="p.id + ' ' + describe(p, filter?.label ?? '').name + '，丝印 ' + p.mark"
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
        <span><i data-kind="power" />供电</span><span><i data-kind="ref" />参考</span>
        <span><i data-kind="gnd" />地</span><span><i data-kind="dap" />调试</span>
        <span><i data-kind="uart" />UART</span><span><i data-kind="aux" />AUX</span>
        <span><i data-kind="can" />CAN</span><span><i data-kind="rs485" />RS485</span>
        <span class="row-hint">{{
          filter?.optional.length ? '虚线为可选接线' : '上排奇数 · 下排偶数'
        }}</span>
      </div>
    </section>

    <div class="details">
      <section class="panel inspector">
        <div class="panel-head">
          <h2><MousePointer2 />引脚详情</h2>
          <span class="position"
            >{{ detail.port }} · {{ detail.num % 2 ? '上排' : '下排' }} · 左起第 {{ column }} 列</span
          >
        </div>
        <div class="identity" aria-live="polite">
          <strong>{{ detail.id }}</strong>
          <h3>{{ detail.name }}</h3>
          <span class="tag">{{ detail.direction }}</span>
        </div>
        <div class="pin-net">
          <span
            >丝印 <code>{{ detail.mark }}</code></span
          ><span
            >网络 <code>{{ detail.net }}</code></span
          >
        </div>
        <div class="connection-line">
          <span>{{ detail.name }}</span>
          <ArrowRight v-if="arrow(detail) === '→'" /><ArrowLeft v-else-if="arrow(detail) === '←'" />
          <MoveHorizontal v-else-if="arrow(detail) === '↔'" /><b v-else>—</b>
          <span
            >{{ detail.target.startsWith('J3-') || detail.direction === '预留' ? '' : '目标板 '
            }}{{ detail.target }}</span
          >
        </div>
        <p class="pin-note">{{ detail.note }}</p>
        <div class="readings">
          <div class="panel-head">
            <h2><Activity />电压读数</h2>
            <button
              v-if="!status && supported"
              class="text-link"
              :disabled="busy"
              @click="emit('connect')"
            >
              <Cable />连接设备
            </button>
            <a v-else-if="status" href="#control" class="text-link">输出控制 →</a>
            <span v-else>离线查看</span>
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
          <h2><ListChecks />{{ guide.label }} 接线清单</h2>
          <button class="text-link" @click="copyList">
            <Check v-if="copied" /><Copy v-else />复制接线
          </button>
        </div>
        <p class="hint">{{ guide.tip }}</p>
        <div class="wire-row captions">
          <span>针号</span><span>信号</span><span /><span>{{
            guide.label === '供电' ? '连接位置' : '目标板'
          }}</span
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
          ><span>{{ w.target }}</span>
          <small v-if="w.optional">可选</small>
        </button>
      </section>
    </div>
    <div class="safety">
      <TriangleAlert />
      <span>目标板自供电时，J3-1 和 J3-2 留空，移除 VOUT 与 VREF_IO 之间的跳帽。</span>
    </div>
  </div>
</template>

<style scoped src="./pinout.css"></style>
