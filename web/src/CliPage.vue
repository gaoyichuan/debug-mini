<script setup lang="ts">
import { t, language } from './i18n'
import { computed, ref } from 'vue'
import { Bot, Download, Copy, Check, FileArchive, SquareTerminal } from 'lucide-vue-next'
import { type Info } from './hid'
import { manifestUrl } from './isp'
const props = defineProps<{ info: Info | null }>()
const copied = ref(-1)
const run = computed(() => 'uv run minictl.py ')
const commands = computed(() => {
  const sn = props.info ? ' --serial ' + props.info.serial : ''
  return [
    [t('listDevices'), run.value + 'list'],
    [t('readInfo'), run.value + 'info' + sn],
    [t('readStatus'), run.value + 'status' + sn],
    [t('monitor30'), run.value + 'monitor --count 30' + sn],
    [t('disableOutput'), run.value + 'power off' + sn],
    [t('set25'), run.value + 'power set 2500' + sn],
    [t('updateOnline'), run.value + 'update --manifest "' + manifestUrl.href + '"' + sn],
    [t('updateFile'), run.value + 'update firmware.bin' + sn],
  ]
})
async function copy(s: string, i: number) {
  try {
    await navigator.clipboard.writeText(s)
    copied.value = i
    setTimeout(() => (copied.value = -1), 1600)
  } catch {
    window.prompt(t('copyCommand'), s)
  }
}
</script>
<template>
  <div class="sub-wrap">
    <div class="sub-head">
      <div>
        <h1>{{ t('cliTitle') }}</h1>
        <p>{{ t('cliIntro') }}</p>
      </div>
      <a class="primary" href="./minictl.py" download><Download />{{ t('downloadCli') }}</a>
    </div>
    <section class="panel agent-skill">
      <div>
        <h2><Bot />{{ t('agentSkill') }}</h2>
        <p>{{ t('skillSummary') }}</p>
        <p>{{ t('skillInstall') }} <code>~/.agents/skills/</code></p>
      </div>
      <a class="outline text-link" href="./debug-mini-skill.zip" download>
        <FileArchive />{{ t('downloadSkill') }}
      </a>
    </section>
    <section class="panel cli">
      <div class="panel-head">
        <h2><SquareTerminal />{{ t('quickStart') }}</h2>
      </div>
      <p>
        {{ t('cliSetup') }}
        <a href="https://docs.astral.sh/uv/getting-started/installation/" target="_blank" rel="noreferrer"
          >uv</a
        >
        {{ t('cliInstall') }}
      </p>
      <div class="command" v-for="([name, cmd], i) in commands" :key="cmd">
        <span>{{ name }}</span><code>{{ cmd }}</code>
        <button class="square" :aria-label="t('copyAction', { name })" @click="copy(cmd, i)">
          <Check v-if="copied === i" /><Copy v-else />
        </button>
      </div>
      <p>
        {{ t('cliMultiple') }} <code>--serial SERIAL</code>{{ language === 'en' ? '. ' : '。'
        }}{{ t('cliPower') }}
      </p>
    </section>
  </div>
</template>
