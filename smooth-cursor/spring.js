export class Spring {
    constructor(config = {}) {
        this.baseDamping = config.damping || 42;
        this.baseStiffness = config.stiffness || 450;
        this.mass = config.mass || 1;
        this.value = config.initial || 0;
        this.target = config.initial || 0;
        this.velocity = 0;
        this.adaptive = config.adaptive !== false;
    }

    set(target) {
        this.target = target;
    }

    update(dt) {
        if (!dt || dt <= 0) return this.value;
        const delta = this.target - this.value;
        const absDelta = Math.abs(delta);

        // macOS Adaptive Curve:
        // When moving micro-distances or stopping, eliminate latency and rubber-banding.
        // When moving normally or fast, provide fluid inertial glide.
        let stiffness = this.baseStiffness;
        let damping = this.baseDamping;

        if (this.adaptive) {
            if (absDelta < 2.0 && Math.abs(this.velocity) < 40) {
                this.value = this.target;
                this.velocity = 0;
                return this.value;
            } else if (absDelta < 8.0) {
                stiffness = this.baseStiffness * 1.6;
                damping = 2 * Math.sqrt(stiffness * this.mass); // Critical damping for precision
            }
        }

        const force = -stiffness * (this.value - this.target) - damping * this.velocity;
        const acceleration = force / this.mass;
        this.velocity += acceleration * dt;
        this.value += this.velocity * dt;
        return this.value;
    }
}
