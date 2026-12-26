<script setup lang="ts">
import { computed, ref, watch } from 'vue'
import { SlidersHorizontal, Minus, Plus, Power, PowerOff } from 'lucide-vue-next'
import { fixed, modes, faultNames, type Reading } from './hid'

const props = defineProps<{ status?: Reading; busy: boolean }>()
const emit = defineEmits<{ power: [mv: number, mode: number]; off: [] }>()
const setpoint = ref<number | string>(3.3)
const active = computed(() => props.status?.armed || props.status?.en)
const mode = computed(() => props.status?.mode ?? 0)
const manual = computed(() => mode.value === 0)
const mv = computed(() => (manual.value ? Math.round(Number(setpoint.value) * 1000) : fixed[mode.value]))
const valid = computed(() => mv.value >= 1800 && mv.value <= 5000)
const message = computed(() => {
  const st = props.status
  if (!st) return '连接设备后可控制输出'
  if (st.resetRequired) return faultNames[st.fault] + ' · 请检查电源并复位设备'
  if (st.alert || st.currentWarning) return '电流告警 · 额定 500 mA，750 mA 告警，1 A 关断'
  if (mode.value === 3) return '请检查 SW2 档位'
  if (!st.timer || !st.ina) return '请检查电源监测状态'
  if (st.pending) return '正在等待 VOUT 降至 150 mV 以内，随后自动启动'
  if (st.ramp) return '正在调节输出电压'
  if (!st.armed && st.mv > 150) return '请等待 VOUT 降至 150 mV 以内'
  if (st.fault) return '上次关断 · ' + (faultNames[st.fault] ?? st.fault) + '，可重新开启'
  if (!manual.value) return '电压由实体开关 SW2 决定'
  return active.value ? '在线改压时保持供电，每 2 ms 调整 20 mV' : '页面关闭后仍保持供电'
})
const canStart = computed(() => {
  const s = props.status
  return (
    s &&
    valid.value &&
    !props.busy &&
    s.timer &&
    s.ina &&
    !s.alert &&
    !s.resetRequired &&
    !s.pending &&
    (active.value ? manual.value && s.target !== mv.value : s.mv <= 150)
  )
})
watch(
  () => props.status?.mode,
  (m) => {
    if (m === 0) setpoint.value = (props.status?.target || 3300) / 1000
  },
  { immediate: true },
)
function step(n: number) {
  setpoint.value = Math.min(5000, Math.max(1800, (mv.value || 1800) + n)) / 1000
}
</script>
<template>
  <section class="panel supply">
    <div class="panel-head">
      <h2><SlidersHorizontal />输出控制</h2>
      <span :class="['tag', { good: status?.en, bad: status?.fault }]"
        ><i />{{
          !status
            ? '未连接'
            : status.fault
              ? '故障'
              : status.en
                ? '输出中'
                : status.pending || status.armed
                  ? '等待开启'
                  : '已关闭'
        }}</span
      >
    </div>
    <div class="field-caption">
      <label for="mv">目标电压</label
      ><span
        >SW2 <b>{{ status ? modes[mode] : '—' }}</b></span
      >
    </div>
    <div class="setpoint">
      <button title="降低 0.1 V" @click="step(-100)" :disabled="!manual || mv <= 1800"><Minus /></button>
      <div>
        <input
          id="mv"
          type="number"
          min="1.8"
          max="5"
          step="0.001"
          :disabled="!manual"
          :value="manual ? setpoint : mv / 1000"
          @change="setpoint = Number(($event.target as HTMLInputElement).value)"
          @input="setpoint = ($event.target as HTMLInputElement).value"
        />
        <span>V</span>
      </div>
      <button title="升高 0.1 V" @click="step(100)" :disabled="!manual || mv >= 5000"><Plus /></button>
    </div>
    <input
      class="slide"
      type="range"
      aria-label="调节目标电压"
      min="1800"
      max="5000"
      step="10"
      :value="mv"
      :style="{ '--fill': Math.min(100, Math.max(0, (mv - 1800) / 32)) + '%' }"
      :disabled="!manual"
      @input="setpoint = Number(($event.target as HTMLInputElement).value) / 1000"
    />
    <div class="quick">
      <button
        v-for="n in [1.8, 2.5, 3.3, 5]"
        :key="n"
        :class="{ chosen: mv === n * 1000 }"
        :disabled="!manual"
        @click="setpoint = n"
      >
        {{ n.toFixed(1) }} V
      </button>
    </div>
    <p
      :class="[
        'supply-hint',
        { danger: !valid || status?.fault || status?.currentWarning || status?.alert },
      ]"
    >
      {{ valid ? message : '电压范围 1.8–5 V' }}
    </p>
    <div class="power-actions">
      <button class="primary" :disabled="!canStart" @click="emit('power', mv, mode)">
        <Power />{{ active ? '应用电压' : '开启输出' }}
      </button>
      <button class="outline" :disabled="!status || busy" @click="emit('off')"><PowerOff />关闭</button>
    </div>
  </section>
</template>
