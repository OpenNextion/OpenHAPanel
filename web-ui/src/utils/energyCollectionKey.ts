export const ENERGY_COLLECTION_KEY_PREFIX = 'energy_';

export const isEnergyCollectionKeyValid = (value: unknown): value is string => typeof value === 'string' && (value === '' || value.startsWith(ENERGY_COLLECTION_KEY_PREFIX));

/** The fixed prefix is outside the editable input; accept a full key on paste. */
export function editEnergyCollectionKey(current: string, input: string, pasted = false) {
    if (!current.startsWith(ENERGY_COLLECTION_KEY_PREFIX)) return input;
    if (pasted && input.startsWith(ENERGY_COLLECTION_KEY_PREFIX)) return input;
    return ENERGY_COLLECTION_KEY_PREFIX + input;
}
