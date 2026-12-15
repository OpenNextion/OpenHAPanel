<script lang="ts">
    import type { HTMLInputAttributes } from 'svelte/elements';

    interface Props extends Omit<HTMLInputAttributes, 'type' | 'value' | 'prefix'> {
        label: string;
        value?: string | number;
        type?: 'text' | 'number';
        prefix?: string;
        invalid?: boolean;
    }

    let { label, value = '', type = 'text', prefix = '', invalid = false, disabled = false, ...inputProps }: Props = $props();
    const componentId = $props.id();
    const prefixId = `${componentId}-prefix`;
    const hasValue = $derived(Boolean(prefix) || (value !== undefined && String(value).length > 0));
    const description = $derived([inputProps['aria-describedby'], prefix ? prefixId : undefined].filter(Boolean).join(' ') || undefined);
</script>

<label class="ha-text-field" class:has-value={hasValue} class:number-field={type === 'number'} class:invalid class:disabled>
    <span class="field-label">{label}</span>
    <span class="field-control">
        {#if prefix}<span id={prefixId} class="field-prefix">{prefix}</span>{/if}
        <input {...inputProps} {type} value={value ?? ''} {disabled} aria-invalid={invalid} aria-describedby={description} />
    </span>
</label>

<style lang="scss">
    .ha-text-field {
        position:relative;
        display:block;
        width:100%;
        min-width:0;
        margin:0;
        border-bottom:1px solid var(--body-text-color-grey, var(--bs-secondary-color));
        border-radius:0.25rem 0.25rem 0 0;
        background:var(--entity-field-bg, var(--bs-body-bg));
        color:var(--bs-body-color);
        font-size:0.875rem;
        cursor:text;
    }
    .field-label {
        position:absolute;
        top:50%;
        inset-inline:0.75rem;
        overflow:hidden;
        transform:translateY(-50%);
        color:var(--body-text-color-grey, var(--bs-secondary-color));
        line-height:1.25rem;
        text-overflow:ellipsis;
        white-space:nowrap;
        pointer-events:none;
    }
    .has-value .field-label,
    .ha-text-field:focus-within .field-label { top:0.5rem; transform:none; font-size:0.75rem; line-height:1rem; }
    .number-field .field-label { inset-inline-end:2rem; }
    .field-control { display:flex; min-width:0; min-height:3.5rem; padding:1rem 0.75rem; align-items:center; }
    .has-value .field-control,
    .ha-text-field:focus-within .field-control { padding-block:1.5rem 0.5rem; }
    .field-prefix { flex:0 0 auto; user-select:none; }
    input { width:100%; min-width:0; height:1.5rem; margin:0; padding:0; flex:1 1 auto; border:0; border-radius:0; outline:0; background:transparent; color:inherit; font:inherit; line-height:1.5rem; }
    input::placeholder { color:var(--body-text-color-grey, var(--bs-secondary-color)); opacity:0; }
    .has-value input::placeholder,
    .ha-text-field:focus-within input::placeholder { opacity:1; }
    .ha-text-field::after { position:absolute; inset-inline:0; bottom:-1px; height:2px; background:var(--ha-form-accent-color); content:''; transform:scaleX(0); }
    .ha-text-field:focus-within::after { transform:scaleX(1); }
    .ha-text-field:focus-within .field-label { color:var(--ha-form-accent-color); }
    .invalid { border-bottom-color:var(--bs-danger); }
    .invalid .field-label,
    .invalid:focus-within .field-label { color:var(--bs-danger); }
    .invalid::after { background:var(--bs-danger); }
    .disabled { opacity:0.45; cursor:default; }
    input:disabled { cursor:default; }
</style>
