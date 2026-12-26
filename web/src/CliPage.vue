<script setup lang="ts">
import { computed, ref } from 'vue'
import { Download, Copy, Check, SquareTerminal } from 'lucide-vue-next'
import { type Info } from './hid'
import { manifestUrl } from './isp'
const props = defineProps<{ info: Info | null }>()
const copied = ref(-1)
const run = computed(() => 'uv run minictl.py ')
const commands = computed(() => {
  const sn = props.info ? ' --serial ' + props.info.serial : ''
  return [
    ['列出设备', run.value + 'list'],
    ['读取版本和序列号', run.value + 'info' + sn],
    ['查询状态', run.value + 'status' + sn],
    ['连续监测 30 帧', run.value + 'monitor --count 30' + sn],
    ['关闭输出', run.value + 'power off' + sn],
    ['ADJ 档开启 2.5 V', run.value + 'power set 2500' + sn],
    ['从本站更新固件', run.value + 'update --manifest "' + manifestUrl.href + '"' + sn],
    ['从本地文件更新', run.value + 'update firmware.bin' + sn],
  ]
})
async function copy(s: string, i: number) {
  try {
    await navigator.clipboard.writeText(s)
    copied.value = i
    setTimeout(() => (copied.value = -1), 1600)
  } catch {
    window.prompt('复制命令', s)
  }
}
</script>
<template>
  <div class="sub-wrap">
    <div class="sub-head">
      <div>
        <h1>命令行工具</h1>
        <p>macOS、Windows 和 Linux 使用相同的 HID 命令。</p>
      </div>
      <a class="primary" href="./minictl.py" download><Download />下载 CLI</a>
    </div>
    <section class="panel cli">
      <div class="panel-head">
        <h2><SquareTerminal />快速使用</h2>
      </div>
      <p>
        下载 minictl.py 后，在文件所在目录运行下列命令。<a
          href="https://docs.astral.sh/uv/getting-started/installation/"
          target="_blank"
          rel="noreferrer"
          >uv</a
        >
        会自动安装 HIDAPI。也可用 Python 3.10+ 安装 hidapi 后将 uv run 换成 python。切换到 CLI
        前请断开网页连接。
      </p>
      <div class="command" v-for="([name, cmd], i) in commands" :key="name">
        <span>{{ name }}</span><code>{{ cmd }}</code>
        <button class="square" :aria-label="'复制' + name" @click="copy(cmd, i)">
          <Check v-if="copied === i" /><Copy v-else />
        </button>
      </div>
      <p>
        多台设备请追加 <code>--serial 设备序列号</code>。持续输出在 CLI 退出后仍会保持，请用 power off
        关闭。
      </p>
    </section>
  </div>
</template>
