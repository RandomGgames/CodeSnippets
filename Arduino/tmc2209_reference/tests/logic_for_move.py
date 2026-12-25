
import math
import random
from dataclasses import dataclass

import matplotlib.pyplot as plt
import numpy as np


# ============================================================
# MOTOR CONFIGURATION
# ============================================================

@dataclass
class Motor:
    """
    Python equivalent of the relevant Arduino Motor configuration.

    Position is stored in integer steps, just like the Arduino
    currentPositionSteps and targetPositionSteps variables.

    Only properties relevant to movement planning are included.
    UART, pins, homing, and driver-current settings do not affect
    the motion-profile mathematics being tested.
    """

    # Configuration
    name: str

    stepsPerUnit: float

    softLimitsEnabled: bool
    minPosition: float
    maxPosition: float

    maxSpeed: float
    acceleration: float

    # Runtime position
    currentPositionSteps: int
    targetPositionSteps: int

    @property
    def startPosition(self):
        return self.currentPositionSteps / self.stepsPerUnit

    @property
    def targetPosition(self):
        return self.targetPositionSteps / self.stepsPerUnit

    @property
    def distance(self):
        return abs(self.targetPosition - self.startPosition)

    @property
    def direction(self):
        difference = self.targetPosition - self.startPosition

        if difference > 0:
            return 1
        elif difference < 0:
            return -1

        return 0


def create_motor(
    name,
    start_position,
    target_position,
    steps_per_unit=1.0,
    max_speed=100.0,
    acceleration=100.0,
    soft_limits_enabled=False,
    min_position=0.0,
    max_position=360.0
):
    """
    Create a motor configuration.

    Positions are provided in physical units, then converted
    into integer steps to simulate Arduino position storage.
    """

    if steps_per_unit <= 0:
        raise ValueError("steps_per_unit must be positive")

    current_steps = round(start_position * steps_per_unit)
    target_steps = round(target_position * steps_per_unit)

    return Motor(
        name=name,
        stepsPerUnit=steps_per_unit,
        softLimitsEnabled=soft_limits_enabled,
        minPosition=min_position,
        maxPosition=max_position,
        maxSpeed=max_speed,
        acceleration=acceleration,
        currentPositionSteps=current_steps,
        targetPositionSteps=target_steps
    )


# ============================================================
# MOTOR VALIDATION
# ============================================================

def validate_motors(motors):

    if not motors:
        raise ValueError("At least one motor is required")

    for motor in motors:

        if motor.stepsPerUnit <= 0:
            raise ValueError(
                f"{motor.name}: stepsPerUnit must be positive"
            )

        if motor.maxSpeed <= 0:
            raise ValueError(
                f"{motor.name}: maxSpeed must be positive"
            )

        if motor.acceleration <= 0:
            raise ValueError(
                f"{motor.name}: acceleration must be positive"
            )

        if not all(math.isfinite(value) for value in (
            motor.stepsPerUnit,
            motor.maxSpeed,
            motor.acceleration,
            motor.startPosition,
            motor.targetPosition
        )):
            raise ValueError(
                f"{motor.name}: motor configuration contains "
                "a non-finite value"
            )

        if motor.softLimitsEnabled:

            for position_name, position in (
                ("start", motor.startPosition),
                ("target", motor.targetPosition)
            ):

                if not (
                    motor.minPosition
                    <= position
                    <= motor.maxPosition
                ):
                    raise ValueError(
                        f"{motor.name}: {position_name} position "
                        f"{position:.4f} is outside soft limits "
                        f"({motor.minPosition} to {motor.maxPosition})"
                    )


# ============================================================
# MOTION PLANNING
# ============================================================

def required_duration(distance, acceleration, speed_limit):
    """
    Calculate the minimum movement duration for one motor.

    The motor accelerates at its configured acceleration,
    cruises if necessary, then decelerates at the same rate.

    speed_limit is the maximum permitted cruising speed.

    Returns the minimum possible total duration.
    """

    distance = abs(distance)

    if distance == 0:
        return 0.0

    # Maximum possible speed for a triangular move.
    triangular_peak = math.sqrt(acceleration * distance)

    # Do not exceed either the configured speed limit
    # or the maximum speed possible for this distance.
    peak_limit = min(speed_limit, triangular_peak)

    # Total duration:
    #
    # Acceleration time  = peak_limit / acceleration
    # Deceleration time  = peak_limit / acceleration
    # Cruising distance  = distance - peak_limit² / acceleration
    #
    # Simplified total duration:
    #
    # T = distance / peak_limit + peak_limit / acceleration

    return (
        distance / peak_limit
        + peak_limit / acceleration
    )


def plan_synchronized(motors, feed_rate):
    """
    Generate synchronized movement profiles.

    feed_rate:
        Requested maximum speed for the motor traveling
        the greatest distance, in units/second.

    Each motor:
        Uses its own configured acceleration.
        Uses its own configured maximum speed.
        Has equal acceleration and deceleration durations.
        Can have a different cruising duration.

    All motors share the same total movement duration.
    """

    if not math.isfinite(feed_rate) or feed_rate <= 0:
        raise ValueError("Feed rate must be positive and finite")

    validate_motors(motors)

    moving = [
        motor for motor in motors
        if motor.distance > 0
    ]

    # No motors need to move.
    if not moving:

        return [
            {
                "name": motor.name,
                "start_position": motor.startPosition,
                "target_position": motor.targetPosition,
                "start_steps": motor.currentPositionSteps,
                "target_steps": motor.targetPositionSteps,
                "steps_required": 0,
                "distance": 0.0,
                "direction": 0,
                "acceleration": motor.acceleration,
                "max_speed": motor.maxSpeed,
                "accel_time": 0.0,
                "cruise_time": 0.0,
                "decel_time": 0.0,
                "peak_speed": 0.0,
                "total_time": 0.0,
                "steps_per_unit": motor.stepsPerUnit
            }
            for motor in motors
        ]

    # --------------------------------------------------------
    # Find the motor traveling the greatest distance.
    # --------------------------------------------------------

    farthest = max(
        moving,
        key=lambda motor: motor.distance
    )

    # Its requested speed cannot exceed its configured maxSpeed.
    farthest_speed_limit = min(
        feed_rate,
        farthest.maxSpeed
    )

    # Calculate the initial duration using the requested feed rate.
    total_time = required_duration(
        farthest.distance,
        farthest.acceleration,
        farthest_speed_limit
    )

    # --------------------------------------------------------
    # Check the speed limits of every other motor.
    # --------------------------------------------------------

    for motor in moving:

        motor_time = required_duration(
            motor.distance,
            motor.acceleration,
            motor.maxSpeed
        )

        total_time = max(total_time, motor_time)

    # --------------------------------------------------------
    # Calculate each motor's individual motion profile.
    # --------------------------------------------------------

    plans = []

    for motor in motors:

        distance = motor.distance
        acceleration = motor.acceleration

        if distance == 0:

            accel_time = 0.0
            cruise_time = 0.0
            peak_speed = 0.0

        else:

            # From the distance equation:
            #
            # D = a * t_accel * (T - t_accel)
            #
            # Rearranged:
            #
            # a*t² - a*T*t + D = 0
            #
            # Solve for the smaller root.

            discriminant = (
                total_time**2
                - 4.0 * distance / acceleration
            )

            if discriminant < -1e-8:
                raise ArithmeticError(
                    f"{motor.name}: no feasible synchronized profile"
                )

            discriminant = max(0.0, discriminant)

            # Numerically stable version of the smaller quadratic root.
            accel_time = (
                (2.0 * distance / acceleration)
                / (
                    total_time
                    + math.sqrt(discriminant)
                )
            )

            # Peak speed reached after acceleration.
            peak_speed = acceleration * accel_time

            # Remaining time is spent cruising.
            cruise_time = max(
                0.0,
                total_time - 2.0 * accel_time
            )

        plans.append({
            "name": motor.name,

            "start_position": motor.startPosition,
            "target_position": motor.targetPosition,

            "start_steps": motor.currentPositionSteps,
            "target_steps": motor.targetPositionSteps,

            "steps_required": abs(
                motor.targetPositionSteps
                - motor.currentPositionSteps
            ),

            "steps_per_unit": motor.stepsPerUnit,

            "distance": distance,
            "direction": motor.direction,

            "acceleration": acceleration,
            "max_speed": motor.maxSpeed,

            "accel_time": accel_time,
            "cruise_time": cruise_time,
            "decel_time": accel_time,

            "peak_speed": peak_speed,

            # Every motor shares the same total duration,
            # including motors that do not need to move.
            "total_time": total_time
        })

    return plans


# ============================================================
# POSITION AND SPEED CALCULATIONS
# ============================================================

def distance_at(plan, time_s):
    """Calculate positive distance traveled at a particular time."""

    distance = plan["distance"]
    total_time = plan["total_time"]

    acceleration = plan["acceleration"]

    accel_time = plan["accel_time"]
    cruise_time = plan["cruise_time"]
    peak_speed = plan["peak_speed"]

    if distance == 0 or total_time == 0:
        return 0.0

    time_s = min(max(time_s, 0.0), total_time)

    # --------------------------------------------------------
    # Acceleration phase
    # --------------------------------------------------------

    if time_s <= accel_time:

        return 0.5 * acceleration * time_s**2

    # --------------------------------------------------------
    # Cruising phase
    # --------------------------------------------------------

    if time_s <= accel_time + cruise_time:

        accel_distance = (
            0.5 * acceleration * accel_time**2
        )

        cruise_elapsed = time_s - accel_time

        return (
            accel_distance
            + peak_speed * cruise_elapsed
        )

    # --------------------------------------------------------
    # Deceleration phase
    # --------------------------------------------------------

    remaining_time = total_time - time_s

    return (
        distance
        - 0.5 * acceleration * remaining_time**2
    )


def position_at(plan, time_s):
    """Calculate actual position at a particular time."""

    traveled = distance_at(plan, time_s)

    return (
        plan["start_position"]
        + traveled * plan["direction"]
    )


def speed_at(plan, time_s):
    """Calculate signed speed at a particular time."""

    if plan["distance"] == 0:
        return 0.0

    total_time = plan["total_time"]

    acceleration = plan["acceleration"]

    accel_time = plan["accel_time"]
    cruise_time = plan["cruise_time"]
    peak_speed = plan["peak_speed"]

    time_s = min(max(time_s, 0.0), total_time)

    # Acceleration phase.
    if time_s <= accel_time:

        speed = acceleration * time_s

    # Cruising phase.
    elif time_s <= accel_time + cruise_time:

        speed = peak_speed

    # Deceleration phase.
    else:

        remaining_time = total_time - time_s

        speed = acceleration * remaining_time

    return speed * plan["direction"]


def acceleration_at(plan, time_s):
    """Calculate signed acceleration at a particular time."""

    if plan["distance"] == 0:
        return 0.0

    if time_s < 0 or time_s > plan["total_time"]:
        return 0.0

    accel_time = plan["accel_time"]
    cruise_time = plan["cruise_time"]

    if time_s < accel_time:
        return plan["acceleration"] * plan["direction"]

    if time_s < accel_time + cruise_time:
        return 0.0

    if time_s < plan["total_time"]:
        return -plan["acceleration"] * plan["direction"]

    return 0.0


# ============================================================
# GRAPHING
# ============================================================

def plot_results(motors, plans, scenario_name):

    total_time = max(
        (plan["total_time"] for plan in plans),
        default=0.0
    )

    if total_time <= 0:
        print(f"{scenario_name}: Nothing to graph.")
        return

    time_values = np.linspace(
        0.0,
        total_time,
        1200
    )

    # --------------------------------------------------------
    # GRAPH 1: SPEED VS TIME
    # --------------------------------------------------------

    fig, ax = plt.subplots(figsize=(12, 6))

    for plan in plans:

        speeds = [
            speed_at(plan, t)
            for t in time_values
        ]

        ax.plot(
            time_values,
            speeds,
            label=plan["name"],
            linewidth=2
        )

        # Show configured maximum speed.
        ax.axhline(
            plan["max_speed"],
            linestyle=":",
            alpha=0.25
        )

        ax.axhline(
            -plan["max_speed"],
            linestyle=":",
            alpha=0.25
        )

    ax.set_title(
        f"{scenario_name}\nMotor Speed vs. Time"
    )

    ax.set_xlabel("Time (seconds)")
    ax.set_ylabel("Speed (units/second)")

    ax.grid(True)
    ax.legend()
    fig.tight_layout()

    # --------------------------------------------------------
    # GRAPH 2: POSITION VS TIME
    # --------------------------------------------------------

    fig, ax = plt.subplots(figsize=(12, 6))

    for plan in plans:

        positions = [
            position_at(plan, t)
            for t in time_values
        ]

        ax.plot(
            time_values,
            positions,
            label=plan["name"],
            linewidth=2
        )

        # Starting position.
        ax.scatter(
            [0],
            [plan["start_position"]],
            marker="o",
            s=65,
            zorder=5
        )

        # Target position.
        ax.scatter(
            [total_time],
            [plan["target_position"]],
            marker="x",
            s=90,
            zorder=5
        )

        # Reference lines.
        ax.axhline(
            plan["start_position"],
            linestyle=":",
            alpha=0.2
        )

        ax.axhline(
            plan["target_position"],
            linestyle="--",
            alpha=0.2
        )

    ax.set_title(
        f"{scenario_name}\nMotor Position vs. Time"
    )

    ax.set_xlabel("Time (seconds)")
    ax.set_ylabel("Position (units)")

    ax.grid(True)
    ax.legend()
    fig.tight_layout()

    plt.show()


# ============================================================
# MOTION PROFILE VALIDATION
# ============================================================

def validate_plans(motors, plans, feed_rate):

    if len(motors) != len(plans):
        raise AssertionError("Motor and plan counts do not match")

    if not plans:
        return

    common_time = plans[0]["total_time"]

    # --------------------------------------------------------
    # Check shared movement duration.
    # --------------------------------------------------------

    for plan in plans:

        assert math.isclose(
            plan["total_time"],
            common_time,
            rel_tol=1e-10,
            abs_tol=1e-10
        ), f"{plan['name']}: movement duration differs"

    moving_indices = [
        index
        for index, plan in enumerate(plans)
        if plan["distance"] > 0
    ]

    if not moving_indices:
        return

    # --------------------------------------------------------
    # Find the farthest motor.
    # --------------------------------------------------------

    farthest_index = max(
        moving_indices,
        key=lambda index: plans[index]["distance"]
    )

    # Its cruising speed must not exceed the requested feed rate.
    assert (
        plans[farthest_index]["peak_speed"]
        <= feed_rate + 1e-7
    ), "Farthest motor exceeded requested feed rate"

    # --------------------------------------------------------
    # Check each motor.
    # --------------------------------------------------------

    for motor, plan in zip(motors, plans):

        distance = plan["distance"]
        acceleration = motor.acceleration

        # Check start and target positions.
        assert math.isclose(
            position_at(plan, 0.0),
            motor.startPosition,
            abs_tol=1e-7
        ), f"{motor.name}: incorrect start position"

        assert math.isclose(
            position_at(plan, common_time),
            motor.targetPosition,
            abs_tol=1e-6
        ), f"{motor.name}: incorrect target position"

        # Check required step count.
        assert (
            plan["steps_required"]
            == abs(
                motor.targetPositionSteps
                - motor.currentPositionSteps
            )
        ), f"{motor.name}: incorrect step count"

        # Check acceleration and deceleration durations.
        assert math.isclose(
            plan["accel_time"],
            plan["decel_time"],
            abs_tol=1e-10
        ), f"{motor.name}: acceleration/deceleration times differ"

        # Check cruising duration.
        assert (
            plan["cruise_time"] >= -1e-9
        ), f"{motor.name}: negative cruising duration"

        # Check maximum speed.
        assert (
            plan["peak_speed"]
            <= motor.maxSpeed + 1e-7
        ), f"{motor.name}: exceeded maximum speed"

        # Check configured acceleration.
        assert math.isclose(
            plan["peak_speed"],
            acceleration * plan["accel_time"],
            rel_tol=1e-9,
            abs_tol=1e-8
        ), f"{motor.name}: acceleration calculation incorrect"

        # Check total distance equation:
        #
        # D = a*t_accel² + V*t_cruise

        calculated_distance = (
            acceleration * plan["accel_time"]**2
            + plan["peak_speed"] * plan["cruise_time"]
        )

        assert math.isclose(
            calculated_distance,
            distance,
            rel_tol=1e-9,
            abs_tol=1e-6
        ), f"{motor.name}: distance calculation incorrect"

        # ----------------------------------------------------
        # Check movement throughout the entire profile.
        # ----------------------------------------------------

        previous_position = motor.startPosition

        sample_count = 500

        for sample in range(sample_count + 1):

            time_s = (
                common_time * sample / sample_count
                if common_time > 0 else 0.0
            )

            position = position_at(plan, time_s)
            speed = speed_at(plan, time_s)
            actual_acceleration = acceleration_at(plan, time_s)

            # Position must not move in the wrong direction.
            if plan["direction"] > 0:

                assert (
                    position >= previous_position - 1e-7
                ), f"{motor.name}: position moved backward"

                assert (
                    position <= motor.targetPosition + 1e-6
                ), f"{motor.name}: exceeded target position"

            elif plan["direction"] < 0:

                assert (
                    position <= previous_position + 1e-7
                ), f"{motor.name}: position moved forward"

                assert (
                    position >= motor.targetPosition - 1e-6
                ), f"{motor.name}: exceeded target position"

            # Speed must never exceed configured maximum.
            assert (
                abs(speed) <= motor.maxSpeed + 1e-7
            ), f"{motor.name}: speed limit exceeded"

            # Acceleration must never exceed configured acceleration.
            assert (
                abs(actual_acceleration)
                <= motor.acceleration + 1e-7
            ), f"{motor.name}: acceleration limit exceeded"

            previous_position = position

        # ----------------------------------------------------
        # Check final speed.
        # ----------------------------------------------------

        assert math.isclose(
            speed_at(plan, common_time),
            0.0,
            abs_tol=1e-8
        ), f"{motor.name}: did not finish at zero speed"


# ============================================================
# PRINT MOTION PROFILE
# ============================================================

def print_results(motors, plans, scenario_name):

    print("\n" + "=" * 85)
    print(scenario_name)
    print("=" * 85)

    print(
        f"{'Motor':<14}"
        f"{'Start':>10}"
        f"{'Target':>10}"
        f"{'Distance':>11}"
        f"{'Accel':>10}"
        f"{'Cruise':>10}"
        f"{'Decel':>10}"
        f"{'Peak Speed':>13}"
    )

    print("-" * 85)

    for motor, plan in zip(motors, plans):

        print(
            f"{motor.name:<14}"
            f"{motor.startPosition:>10.2f}"
            f"{motor.targetPosition:>10.2f}"
            f"{plan['distance']:>11.2f}"
            f"{plan['accel_time']:>10.3f}"
            f"{plan['cruise_time']:>10.3f}"
            f"{plan['decel_time']:>10.3f}"
            f"{plan['peak_speed']:>13.3f}"
        )

        profile_type = (
            "TRIANGULAR"
            if plan["cruise_time"] < 1e-8
            else "TRAPEZOIDAL"
        )

        print(
            f"    {profile_type}"
            f" | Steps: {plan['steps_required']}"
            f" | Max speed: {motor.maxSpeed}"
            f" | Acceleration: {motor.acceleration}"
        )

    if plans:
        print("-" * 85)
        print(
            f"Shared movement duration: "
            f"{plans[0]['total_time']:.4f} seconds"
        )


# ============================================================
# EXAMPLE SCENARIOS
# ============================================================

def create_examples():

    examples = []

    # --------------------------------------------------------
    # EXAMPLE 1
    # Different distances, different accelerations.
    # All motors move in the positive direction.
    # --------------------------------------------------------

    examples.append({
        "name": "Example 1 - Different Distances",
        "feed_rate": 30.0,
        "motors": [
            create_motor(
                "Motor 1",
                start_position=0,
                target_position=120,
                steps_per_unit=10,
                max_speed=60,
                acceleration=10
            ),
            create_motor(
                "Motor 2",
                start_position=30,
                target_position=120,
                steps_per_unit=20,
                max_speed=45,
                acceleration=20
            ),
            create_motor(
                "Motor 3",
                start_position=100,
                target_position=140,
                steps_per_unit=5,
                max_speed=50,
                acceleration=15
            )
        ]
    })

    # --------------------------------------------------------
    # EXAMPLE 2
    # Motors moving in opposite directions.
    # --------------------------------------------------------

    examples.append({
        "name": "Example 2 - Opposite Directions",
        "feed_rate": 40.0,
        "motors": [
            create_motor(
                "Motor 1",
                start_position=0,
                target_position=150,
                steps_per_unit=20,
                max_speed=80,
                acceleration=25
            ),
            create_motor(
                "Motor 2",
                start_position=200,
                target_position=50,
                steps_per_unit=10,
                max_speed=70,
                acceleration=15
            ),
            create_motor(
                "Motor 3",
                start_position=-50,
                target_position=25,
                steps_per_unit=40,
                max_speed=90,
                acceleration=35
            )
        ]
    })

    # --------------------------------------------------------
    # EXAMPLE 3
    # Short movements that may result in triangular profiles.
    # --------------------------------------------------------

    examples.append({
        "name": "Example 3 - Short Triangular Moves",
        "feed_rate": 100.0,
        "motors": [
            create_motor(
                "Motor 1",
                start_position=0,
                target_position=5,
                steps_per_unit=100,
                max_speed=100,
                acceleration=100
            ),
            create_motor(
                "Motor 2",
                start_position=20,
                target_position=23,
                steps_per_unit=200,
                max_speed=80,
                acceleration=200
            ),
            create_motor(
                "Motor 3",
                start_position=50,
                target_position=70,
                steps_per_unit=10,
                max_speed=120,
                acceleration=50
            )
        ]
    })

    # --------------------------------------------------------
    # EXAMPLE 4
    # One motor has a restrictive maximum speed.
    # It should force the entire movement to take longer.
    # --------------------------------------------------------

    examples.append({
        "name": "Example 4 - Restrictive Motor Speed",
        "feed_rate": 50.0,
        "motors": [
            create_motor(
                "Motor 1",
                start_position=0,
                target_position=100,
                steps_per_unit=10,
                max_speed=100,
                acceleration=100
            ),
            create_motor(
                "Motor 2",
                start_position=0,
                target_position=90,
                steps_per_unit=20,
                max_speed=10,
                acceleration=100
            ),
            create_motor(
                "Motor 3",
                start_position=0,
                target_position=30,
                steps_per_unit=5,
                max_speed=80,
                acceleration=80
            )
        ]
    })

    # --------------------------------------------------------
    # EXAMPLE 5
    # Different stepsPerUnit values and nonzero start positions.
    # Includes negative movement and different target positions.
    # --------------------------------------------------------

    examples.append({
        "name": "Example 5 - Different Step Resolutions",
        "feed_rate": 35.0,
        "motors": [
            create_motor(
                "Rotary",
                start_position=45,
                target_position=275,
                steps_per_unit=8.8889,
                max_speed=90,
                acceleration=40
            ),
            create_motor(
                "Linear",
                start_position=150,
                target_position=65,
                steps_per_unit=80,
                max_speed=35,
                acceleration=12
            ),
            create_motor(
                "Auxiliary",
                start_position=-20,
                target_position=40,
                steps_per_unit=320,
                max_speed=75,
                acceleration=60
            )
        ]
    })

    # --------------------------------------------------------
    # EXAMPLE 6
    # One motor does not move.
    # The remaining motors should still synchronize.
    # --------------------------------------------------------

    examples.append({
        "name": "Example 6 - Stationary Motor",
        "feed_rate": 25.0,
        "motors": [
            create_motor(
                "Motor 1",
                start_position=0,
                target_position=100,
                steps_per_unit=10,
                max_speed=60,
                acceleration=20
            ),
            create_motor(
                "Motor 2",
                start_position=50,
                target_position=50,
                steps_per_unit=20,
                max_speed=50,
                acceleration=30
            ),
            create_motor(
                "Motor 3",
                start_position=200,
                target_position=120,
                steps_per_unit=5,
                max_speed=40,
                acceleration=10
            )
        ]
    })

    return examples


# ============================================================
# RANDOMIZED TESTING
# ============================================================

def run_random_tests(random_cases=10000):

    print("\nRunning randomized tests...")

    for case_number in range(random_cases):

        motor_count = random.randint(1, 5)

        motors = []

        for index in range(motor_count):

            steps_per_unit = random.uniform(1.0, 500.0)

            start = random.uniform(-500.0, 500.0)
            target = random.uniform(-500.0, 500.0)

            motors.append(
                create_motor(
                    name=f"Motor {index + 1}",
                    start_position=start,
                    target_position=target,
                    steps_per_unit=steps_per_unit,
                    max_speed=random.uniform(1.0, 300.0),
                    acceleration=random.uniform(1.0, 1000.0)
                )
            )

        feed_rate = random.uniform(1.0, 300.0)

        plans = plan_synchronized(motors, feed_rate)

        try:
            validate_plans(motors, plans, feed_rate)

        except AssertionError as error:

            print(f"\nFAILED RANDOM TEST: {case_number + 1}")
            print(f"Reason: {error}")

            print_results(
                motors,
                plans,
                f"Failed Random Test {case_number + 1}"
            )

            raise

    print(f"All {random_cases:,} randomized tests passed.")


# ============================================================
# RUN EXAMPLES
# ============================================================

def run_examples(show_graphs=True):

    examples = create_examples()

    for example in examples:

        name = example["name"]
        motors = example["motors"]
        feed_rate = example["feed_rate"]

        plans = plan_synchronized(
            motors,
            feed_rate
        )

        validate_plans(
            motors,
            plans,
            feed_rate
        )

        print_results(
            motors,
            plans,
            name
        )

        if show_graphs:
            plot_results(
                motors,
                plans,
                name
            )


# ============================================================
# MAIN
# ============================================================

if __name__ == "__main__":

    # Run the fixed example scenarios and display their graphs.
    print("Running pre-defined examples...")
    run_examples(show_graphs=True)

    print("Performing test on random cases...")
    # Run randomized tests after the examples.
    run_random_tests(random_cases=10000)
