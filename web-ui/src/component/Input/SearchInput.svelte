<script lang="ts">
    import { _ } from 'svelte-i18n';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';

    let { value = $bindable(''), placeholder, ariaLabel = placeholder, oninput }: {
        value?: string;
        placeholder: string;
        ariaLabel?: string;
        oninput?: () => void;
    } = $props();
</script>

<label class="search-input">
    <SvgIcon name="mdi:magnify" />
    <input bind:value {placeholder} aria-label={ariaLabel} {oninput} />
    {#if value}
        <button type="button" aria-label={$_('common.clear')} title={$_('common.clear')} onclick={() => { value = ''; oninput?.(); }}><SvgIcon name="mdi:close" /></button>
    {/if}
</label>

<style lang="scss">
    .search-input { display:flex; width:100%; min-width:0; min-height:3rem; padding:0 0.75rem; align-items:center; gap:0.625rem; border:1px solid var(--picker-border, var(--bs-border-color)); border-radius:0.625rem; color:var(--picker-text, var(--bs-body-color)); font-size:var(--picker-body-size, 1rem); }
    .search-input:focus-within { border-color:var(--primary-button-bg); }
    .search-input > :global(.sf-icon) { flex:0 0 auto; font-size:1.5rem; }
    input { min-width:0; width:100%; padding:0; flex:1; border:0; outline:0; background:transparent; color:inherit; font:inherit; }
    input::placeholder { color:var(--picker-muted, var(--bs-secondary-color)); }
    button { display:inline-flex; padding:0; flex:0 0 auto; border:0; background:transparent; color:var(--picker-muted, var(--bs-secondary-color)); font-size:1.25rem; }
</style>
