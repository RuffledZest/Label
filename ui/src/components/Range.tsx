import { fillOf } from "./rangeFill";
import "./controls.css";

type Props = Omit<React.InputHTMLAttributes<HTMLInputElement>, "type" | "min" | "max" | "value"> & {
  min: number;
  max: number;
  value: number;
  /** Where the filled part starts: the left end, or the value that changes nothing (0 dB, centre). */
  origin?: number;
  [data: `data-${string}`]: string | undefined;
};

/** Label's slider: an ordinary range input (keyboard, screen readers), drawn by controls.css.
 *  Its filled part is in --slider-colour. */
export function Range({ origin, className, style, ...input }: Props) {
  const [from, to] = fillOf(input.value, input.min, input.max, origin);
  return <input type="range" {...input} className={className ? `slider ${className}` : "slider"} style={{ ...style, "--from": from, "--to": to } as React.CSSProperties} />;
}
