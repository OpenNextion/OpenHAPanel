<script lang="ts">
    import { _ } from 'svelte-i18n';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';

    let { message, framed = false }: { message: string; framed?: boolean } = $props();
</script>

{#snippet errorContent()}
<div class="configuration-error-card" role="alert">
    <div class="error-heading"><SvgIcon name="mdi:alert-circle-outline" /><strong>{$_('common.configurationError')}</strong></div>
    <p>{message}</p>
</div>
{/snippet}

{#if framed}
    <div class="configuration-error-frame">{@render errorContent()}</div>
{:else}
    {@render errorContent()}
{/if}

<style lang="scss">
    .configuration-error-frame { min-width:0; width:100%; padding:0.75rem; border:1px solid var(--screen-tile-border); border-radius:var(--screen-card-border-radius); background:var(--screen-tile-background); }
    .configuration-error-card { display:flex; min-width:0; width:100%; padding:1.25rem; flex-direction:column; gap:1rem; border-radius:1rem; background:var(--screen-tone-danger-background); color:var(--screen-text-primary); }
    .error-heading { display:flex; min-width:0; align-items:center; gap:0.75rem; font-size:1rem; }
    .error-heading > :global(.sf-icon) { flex:0 0 auto; color:var(--screen-tone-danger-color); font-size:1.5rem; }
    p { margin:0; font-size:1rem; overflow-wrap:anywhere; }
</style>
