export interface HaChoiceOption<T extends string = string> {
    value: T;
    label: string;
    disabled?: boolean;
}
