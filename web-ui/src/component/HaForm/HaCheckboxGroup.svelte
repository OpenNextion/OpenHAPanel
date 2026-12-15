<script lang="ts" generics="T extends string">
    import type { HaChoiceOption } from './types';

    interface Props {
        label: string;
        options: readonly HaChoiceOption<T>[];
        value?: readonly T[];
        disabled?: boolean;
        onchange: (value: T[]) => void;
    }
    let { label, options, value = [], disabled = false, onchange }: Props = $props();
</script>

<fieldset {disabled} class="ha-checkbox-group">
    <legend>{label}</legend>
    {#each options as option (option.value)}
        <label class:disabled={disabled || option.disabled}>
            <input type="checkbox" value={option.value} checked={value.includes(option.value)} disabled={disabled || option.disabled} onchange={() => onchange(value.includes(option.value) ? value.filter((selected) => selected !== option.value) : [...value, option.value])} />
            <span class="option-label">{option.label}</span>
        </label>
    {/each}
</fieldset>

<style lang="scss">
    @use './haChoice' as choice;
    @include choice.group(2.5rem);
    input { border-radius:0.125rem; }
    input:checked { background:var(--ha-form-accent-color); }
    input::after { position:absolute; top:calc(50% - 1px); left:50%; width:6px; height:12px; transform:translate(-50%, -50%) rotate(45deg); border:solid var(--bs-white); border-width:0 2px 2px 0; content:''; opacity:0; }
    input:checked::after { opacity:1; }
</style>
