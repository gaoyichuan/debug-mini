<script setup lang="ts">
import { t } from './i18n'
import type { Reading } from './hid'
import { groups } from './pinout'
defineProps<{ status?: Reading }>()
const leds = ['PWR', 'OUT', 'DAP', 'TX', 'RX', '485', 'CAN', 'ERR']
const pins = groups.map((g) => g.pins.map((p) => p.mark))
const colors = ['#a5ffab', '#ffae56', '#76d9ff', '', '', '', '#8adeff', '#ff5649']
</script>
<template>
  <svg viewBox="0 0 610 324" :aria-label="t('illustration')" class="art" role="img">
    <defs>
      <linearGradient id="surface" x1="0" y1="0" x2=".84" y2="1">
        <stop stop-color="#55575b" />
        <stop offset=".34" stop-color="#343639" />
        <stop offset="1" stop-color="#1e2023" />
      </linearGradient>
      <linearGradient id="walls" x1="0" y1=".4" x2=".63" y2=".05">
        <stop stop-color="#34363a" />
        <stop offset=".49" stop-color="#191a1e" />
        <stop offset=".52" stop-color="#424449" />
        <stop offset=".555" stop-color="#131419" />
        <stop offset="1" stop-color="#23252a" />
      </linearGradient>
      <linearGradient id="edge" x2="1" y2=".2">
        <stop stop-color="#ff9554" />
        <stop offset=".5" stop-color="#ff621e" />
        <stop offset="1" stop-color="#cd400c" />
      </linearGradient>
      <linearGradient id="gold" x2=".1" y2="1">
        <stop stop-color="#8b4f13" />
        <stop offset=".35" stop-color="#f2bb62" />
        <stop offset=".74" stop-color="#ffd591" />
        <stop offset="1" stop-color="#cb8430" />
      </linearGradient>
      <filter id="shadow" x="-.3" y="-.5" width="1.6" height="2">
        <feGaussianBlur stdDeviation="13" />
      </filter>
      <filter id="glow" x="-1" y="-1" width="3" height="3"><feGaussianBlur stdDeviation="4" /></filter>
      <g id="pin">
        <path d="M0 0v28l1 1h2l1-1V0Z" fill="#7b4116" />
        <rect width="3.6" height="26" fill="url(#gold)" />
        <path d="M0 26h3.6l-1 1.5H1Z" fill="#ffdea8" />
      </g>
    </defs>
    <path d="m87 157 284-73 170 124-282 94z" filter="url(#shadow)" opacity=".78" />
    <path
      d="M88 117v47q0 6 7 12l153 122q9 8 26 3l257-76q12-4 12-12v-47Z"
      fill="url(#walls)"
      stroke="#101114"
    />
    <g transform="matrix(.96 -.286 .602 .48 80 116)">
      <rect
        v-for="i in [91, 86, 19, 14]"
        :key="i"
        :x="-i * 0.277"
        :y="i * 0.439"
        width="310"
        height="278"
        rx="19"
        :fill="i === 91 || i === 19 ? 'url(#edge)' : 'url(#walls)'"
      />
    </g>
    <path d="M88 117v21l168 134 287-85v-21Z" fill="url(#walls)" />
    <g transform="matrix(.96 -.286 .602 .48 80 116)">
      <rect width="310" height="278" rx="19" fill="url(#surface)" stroke="#ff7331" stroke-width="3" />
      <rect x="3" y="3" width="304" height="272" rx="16" fill="none" stroke="#fff" opacity=".16" />
      <g font-family="'IBM Plex Mono',monospace" fill="#ff8242" font-size="10" font-weight="600">
        <path d="m24 39h7l4-11 6 20 4-13 3 4h5" stroke="#ff8242" stroke-width="3" fill="none" />
        <text x="61" y="44" font-family="Manrope" font-size="20" font-weight="800">Debug Mini</text>
        <g font-size="9" text-anchor="end">
          <text x="279" y="31">VOUT</text>
          <text x="279" y="45">ADJ 3V3 5V</text>
        </g>
        <path d="M24 66H284M24 195H284" stroke="#ff8242" opacity=".45" />
        <text x="25" y="90" font-size="8">CAN 120Ω</text>
        <text x="25" y="103" font-size="8">485 120Ω</text>
        <text x="283" y="90" text-anchor="end" font-size="8">REV 2651</text>
        <g v-for="(led, i) in leds" :key="led" :transform="'translate(' + (37 + i * 33.5) + ' 158)'">
          <text y="-12" text-anchor="middle">{{ led }}</text>
          <rect x="-9" y="-1" width="18" height="18" fill="#15171b" rx="2" stroke="#515457" />
          <rect x="-7" y="1" width="14" height="14" fill="#8e969e" rx="1" />
          <rect x="-6" y="2" width="12" height="10" fill="#bac3ca" />
          <g
            v-if="
              status &&
              [
                true,
                status.en,
                status.dap,
                false,
                false,
                false,
                status.can < 4,
                status.fault || status.canFault,
              ][i]
            "
          >
            <rect x="-8" y="0" width="16" height="16" :fill="colors[i]" filter="url(#glow)" />
            <rect x="-6" y="2" width="12" height="12" :fill="colors[i]" />
          </g>
        </g>
        <g v-for="(group, j) in pins" :key="j" :transform="'translate(' + [26, 128, 256][j] + ' 209)'">
          <text :x="group.length * 3.9 - 2" y="3" text-anchor="middle" font-size="10">
            {{ ['DAP', 'UART / AUX', 'BUS'][j] }}
          </text>
          <g
            v-for="i in group.length / 2"
            :key="i"
            :transform="'translate(' + ((i - 1) * 16 + 6) + ' 43) rotate(-90)'"
          >
            <text x="17" y="2" font-size="8">{{ group[(i - 1) * 2] }}</text>
            <text x="-3" y="2" font-size="8">{{ group[(i - 1) * 2 + 1] }}</text>
          </g>
        </g>
      </g>
      <g v-for="(group, i) in pins" :key="i" :transform="'translate(' + [26, 128, 256][i] + ' 278)'">
        <path
          :d="'M-5 3 h' + group.length * 8 + ' l-13 23 h-' + group.length * 8 + 'z'"
          fill="#101215"
          stroke="#08090b"
          stroke-width="2"
        />
        <g v-for="n in group.length / 2" :key="n" :transform="'translate(' + (n - 1) * 16 + ' 0)'">
          <use href="#pin" x="-11" y="21" />
          <use href="#pin" x="-5" y="11" />
        </g>
      </g>
    </g>
  </svg>
</template>
