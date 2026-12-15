<script lang="ts" generics="T extends string">
    import type { HaChoiceOption } from './types';

    interface Props {
        label: string;
        options: readonly HaChoiceOption<T>[];
        value?: T;
        name?: string;
        disabled?: boolean;
        onchange: (value: T) => void;
    }
    const componentId = $props.id();
    let { label, options, value, name = componentId, disabled = false, onchange }: Props = $props();
</script>

<fieldset {disabled} class="ha-radio-group">
    <legend>{label}</legend>
    {#each options as option (option.value)}
        <label class:disabled={disabled || option.disabled}>
            <span class="radio-control">
                <input type="radio" {name} value={option.value} checked={value === option.value} disabled={disabled || option.disabled} onchange={() => onchange(option.value)} />
                <svg viewBox="0 0 20 20" aria-hidden="true" focusable="false">
                    <circle class="radio-ring" cx="10" cy="10" r="9" />
                    <circle class="radio-dot" cx="10" cy="10" r="5" />
                </svg>
            </span>
            <span class="option-label">{option.label}</span>
        </label>
    {/each}
</fieldset>

<style lang="scss">
    @use './haChoice' as choice;
    @include choice.group(3.5rem);
    .radio-control { position:relative; display:block; width:1.25rem; height:1.25rem; flex:0 0 1.25rem; }
    input { position:absolute; inset:0; width:100%; height:100%; border:0; opacity:0; }
    svg { display:block; width:100%; height:100%; border-radius:50%; pointer-events:none; }
    .radio-ring { fill:none; stroke:var(--body-text-color-grey, var(--bs-secondary-color)); stroke-width:2; }
    .radio-dot { fill:var(--ha-form-accent-color); opacity:0; }
    input:checked + svg .radio-ring { stroke:var(--ha-form-accent-color); }
    input:checked + svg .radio-dot { opacity:1; }
    input:focus-visible + svg { outline:2px solid var(--ha-form-accent-color); outline-offset:3px; }
</style>
