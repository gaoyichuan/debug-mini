import vue from '@vitejs/plugin-vue'
import { defineConfig } from 'vite'
import { readFileSync } from 'node:fs'

const files = ['minictl.py', '70-debug-mini.rules', '70-debug-mini-isp.rules']
const read = (name) => readFileSync(new URL('../firmware/tools/' + name, import.meta.url))
export default defineConfig({
  base: './',
  plugins: [
    vue(),
    {
      name: 'include-cli',
      configureServer(server) {
        for (const name of files)
          server.middlewares.use('/' + name, (_, res) => {
            res.setHeader('Content-Type', 'application/octet-stream')
            res.end(read(name))
          })
      },
      generateBundle() {
        for (const fileName of files) this.emitFile({ type: 'asset', fileName, source: read(fileName) })
        const libraries = [
          'vue',
          'lucide-vue-next',
          '@fontsource-variable/manrope',
          '@fontsource/ibm-plex-mono',
        ]
        const notices = libraries.map(
          (lib) =>
            lib +
            '\n' +
            readFileSync(new URL('./node_modules/' + lib + '/LICENSE', import.meta.url), 'utf8'),
        )
        const license = (name) =>
          readFileSync(new URL('../LICENSES/' + name + '.txt', import.meta.url), 'utf8')
        notices.unshift(
          'Debug Mini firmware, CLI and web console\n' + license('MIT'),
          'HPM SDK and board initialization (c) 2023-2026 HPMicro\n' + license('BSD-3-Clause-HPMicro'),
          [
            'CMSIS-DAP (c) 2013-2026 ARM Limited. Adapted for Debug Mini timing and session control.',
            'CherryUSB core (c) 2022 sakumisu. Adapted for the Debug Mini USB interfaces.',
            license('Apache-2.0'),
          ].join('\n'),
        )
        this.emitFile({
          type: 'asset',
          fileName: 'THIRD-PARTY-NOTICES.txt',
          source: notices.join('\n\n'),
        })
      },
    },
  ],
})
