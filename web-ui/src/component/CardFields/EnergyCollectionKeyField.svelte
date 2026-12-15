<script lang="ts">
    import { _ } from 'svelte-i18n';
    import HaTextField from '@/component/HaForm/HaTextField.svelte';
    import { ENERGY_COLLECTION_KEY_PREFIX, editEnergyCollectionKey, isEnergyCollectionKeyValid } from '@/utils/energyCollectionKey';
    let { value = $bindable(''), onchange }: { value?: string; onchange?: (value: string) => void } = $props();
    const valid = $derived(isEnergyCollectionKeyValid(value));
    const hasPrefix = $derived(value.startsWith(ENERGY_COLLECTION_KEY_PREFIX));
    const inputValue = $derived(hasPrefix ? value.slice(ENERGY_COLLECTION_KEY_PREFIX.length) : value);
    const componentId = $props.id();
    const tipsId = `${componentId}-collection-key-tips`;
    const errorId = `${componentId}-collection-key-error`;

    function updateValue(event: Event & { currentTarget: HTMLInputElement }) {
        const pasted = 'inputType' in event && event.inputType === 'insertFromPaste';
        value = editEnergyCollectionKey(value, event.currentTarget.value, pasted);
        event.currentTarget.value = value.startsWith(ENERGY_COLLECTION_KEY_PREFIX) ? value.slice(ENERGY_COLLECTION_KEY_PREFIX.length) : value;
        onchange?.(value);
    }
</script>
<div class="energy-key-field">
    <HaTextField label={$_('page.screen.collectionKey')} value={inputValue} prefix={hasPrefix ? ENERGY_COLLECTION_KEY_PREFIX : ''} placeholder={hasPrefix ? undefined : $_('page.screen.collectionKeyPlaceholder')} invalid={!valid} aria-describedby={valid ? tipsId : `${tipsId} ${errorId}`} oninput={updateValue} maxlength={50}/>
    <p id={tipsId} class="key-tips">{$_('page.screen.collectionKeyTips')}</p>
    {#if !valid}<small id={errorId} class="key-error">{$_('page.screen.collectionKeyError')}</small>{/if}
</div>
<style>
    .energy-key-field { display:flex; min-width:0; flex-direction:column; gap:0.125rem; }
    .key-tips,.key-error { display:block; margin:0; padding-inline:0.75rem; font-size:0.75rem; line-height:1rem; overflow-wrap:anywhere; }
    .key-tips { color:var(--bs-secondary-color); }
    .key-error { color:var(--bs-danger); }
</style>
