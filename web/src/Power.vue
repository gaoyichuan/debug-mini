<script setup lang="ts">
import { t } from './i18n'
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
  if (!st) return t('connectFirst')
  const fault = t(faultNames[st.fault] ?? 'fault')
  if (st.resetRequired) return t('resetFault', { fault })
  if (st.alert || st.currentWarning) return t('currentWarning')
  if (mode.value === 3) return t('checkSwitch')
  if (!st.timer || !st.ina) return t('checkMonitor')
  if (st.pending) return t('waiting')
  if (st.ramp) return t('ramping')
  if (!st.armed && st.mv > 150) return t('discharge')
  if (st.fault) return t('lastFault', { fault })
  if (!manual.value) return t('fixedVoltage')
  return t(active.value ? 'liveVoltage' : 'staysOn')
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
      <h2><SlidersHorizontal />{{ t('outputControl') }}</h2>
      <span :class="['tag', { good: status?.en, bad: status?.fault }]"
        ><i />{{
          t(
            !status
              ? 'offline'
              : status.fault
                ? 'fault'
                : status.en
                  ? 'running'
                  : status.pending || status.armed
                    ? 'pending'
                    : 'off',
          )
        }}</span
      >
    </div>
    <div class="field-caption">
      <label for="mv">{{ t('targetVoltage') }}</label><span
        >SW2 <b>{{ status ? (modes[mode] ?? t('invalid')) : '—' }}</b></span
      >
    </div>
    <div class="setpoint">
      <button :title="t('decrease')" @click="step(-100)" :disabled="!manual || mv <= 1800">
        <Minus />
      </button>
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
      <button :title="t('increase')" @click="step(100)" :disabled="!manual || mv >= 5000">
        <Plus />
      </button>
    </div>
    <input
      class="slide"
      type="range"
      :aria-label="t('adjust')"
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
      {{ valid ? message : t('invalidVoltage') }}
    </p>
    <div class="power-actions">
      <button class="primary" :disabled="!canStart" @click="emit('power', mv, mode)">
        <Power />{{ t(active ? 'apply' : 'turnOn') }}
      </button>
      <button class="outline" :disabled="!status || busy" @click="emit('off')">
        <PowerOff />{{ t('turnOff') }}
      </button>
    </div>
  </section>
</template>
