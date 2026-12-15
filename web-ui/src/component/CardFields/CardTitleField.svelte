<script lang="ts">
    import { _ } from 'svelte-i18n';
    import HaTextField from '@/component/HaForm/HaTextField.svelte';
    let { value = $bindable(''), onchange }: { value?: string; onchange?: (value: string) => void } = $props();
</script>
<div class="card-title-field">
    <HaTextField label={$_('page.screen.titlePlaceholder')} {value} maxlength={50} oninput={(event) => { value = event.currentTarget.value; onchange?.(value); }} />
</div>
