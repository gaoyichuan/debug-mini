import { ref, watchEffect } from 'vue'
import { messages } from './messages'

export type Language = 'en' | 'zh-CN'
export type MessageKey = keyof typeof messages
type Values = Record<string, string | number>
export type Message = MessageKey | { key: MessageKey; values: Values }

const preference = 'mini-language'
export const language = ref<Language>('en')

export function setLanguage(value: Language) {
  language.value = value
  try {
    localStorage.setItem(preference, value)
  } catch {
    // The current tab still works if the browser disallows local storage.
  }
}

export function initLanguage() {
  try {
    if (localStorage.getItem(preference) === 'zh-CN') language.value = 'zh-CN'
  } catch {}
  watchEffect(() => {
    document.documentElement.lang = language.value
    document.title = 'Debug Mini · ' + t('consoleTitle')
  })
}

export function t(message: Message, values?: Values): string {
  const key = typeof message === 'string' ? message : message.key
  const args = typeof message === 'string' ? values : message.values
  const text = messages[key][language.value === 'en' ? 0 : 1]
  return args ? text.replace(/\{(\w+)\}/g, (token, name) => String(args[name] ?? token)) : text
}

// Keep the key until render time so a visible error follows a language change.
export class UiError extends Error {
  constructor(readonly reason: Message) {
    super(t(reason))
  }
}

export function errorMessage(e: unknown): Message {
  if (e instanceof UiError) return e.reason
  if (e instanceof DOMException) return 'usbFailed'
  return 'operationFailed'
}
