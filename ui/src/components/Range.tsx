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
 *  Its filled part is in --slider-colour.
 *
 *  Its onChange hears every move (the browser's "input"). The browser's own "change" is left out: it
 *  comes once more after the pointer is let go, by then with whatever value the engine last sent,
 *  which started the drag again: the fader stayed stuck there and the level went back to it. */
export function Range({ origin, className, style, onChange, ...input }: Props) {
  const [from, to] = fillOf(input.value, input.min, input.max, origin);
  return <input type="range" {...input} onChange={(e) => e.nativeEvent.type !== "change" && onChange?.(e)} className={className ? `slider ${className}` : "slider"} style={{ ...style, "--from": from, "--to": to } as React.CSSProperties} />;
}
