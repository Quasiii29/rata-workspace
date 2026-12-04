#ifndef RATA_ENGINES_CTRL_CIRCUIT_H
#define RATA_ENGINES_CTRL_CIRCUIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/status.h"
#include "engines/calc_steps.h"
#include "engines/ctrl_sys.h"

#define CTRL_CIRC_MAX_NODES 12u
#define CTRL_CIRC_MAX_COMPS 24u
#define CTRL_CIRC_NAME_MAX  20u

typedef enum RataCircuitCompKind {
    CIRC_RES     = 0, /* Resistor R (Ohm) between node_a and node_b */
    CIRC_CAP     = 1, /* Capacitor C (F) between node_a and node_b */
    CIRC_IND     = 2, /* Inductor L (H) between node_a and node_b */
    CIRC_WIRE    = 3, /* Ideal wire short between node_a and node_b */
    CIRC_OPAMP   = 4, /* Ideal Op-Amp: node_a = V+, node_b = V-, node_c = Vout (ref GND=0) */
    CIRC_DCMOTOR = 5  /* Armature DC Motor: node_a = Va+, node_b = Va-, node_c = shaft output */
} RataCircuitCompKind;

typedef enum RataCircuitPreset {
    CIRC_PRESET_RC_LPF      = 0,
    CIRC_PRESET_RLC_2ND     = 1,
    CIRC_PRESET_PASSIVE_LEAD = 2,
    CIRC_PRESET_OPAMP_LEAD  = 3,
    CIRC_PRESET_OPAMP_PID   = 4,
    CIRC_PRESET_DC_MOTOR    = 5,
    CIRC_PRESET_COUNT       = 6
} RataCircuitPreset;

typedef struct RataCircuitNode {
    bool used;
    char label[CTRL_CIRC_NAME_MAX];
    float x;
    float y;
} RataCircuitNode;

typedef struct RataCircuitComp {
    RataCircuitCompKind kind;
    char name[CTRL_CIRC_NAME_MAX];
    int32_t node_a;
    int32_t node_b;
    int32_t node_c;       /* Used by CIRC_OPAMP (Vout) and CIRC_DCMOTOR (shaft output node) */
    double value;         /* R (Ohm), C (F), L (H), or Ra (Ohm) for DC motor */
    char value_str[32];   /* Editable SI string, e.g. "10k", "100n", "25m" */
    /* Extra electromechanical parameters for CIRC_DCMOTOR: */
    double la_h;          /* Armature inductance La (H) */
    double kt_nm_a;       /* Torque / back-EMF constant Kt = Ke (N*m/A = V*s/rad) */
    double j_kgm2;        /* Rotor inertia J (kg*m^2) */
    double b_nms;         /* Viscous friction B (N*m*s/rad) */
    bool motor_pos_out;   /* false = speed Omega(s) [rad/s/V], true = angle Theta(s) [rad/V] */
} RataCircuitComp;

/* Caller-owned RLC + Ideal Op-Amp + DC-Motor schematic model (Node 0 is always GND). */
typedef struct RataCtrlCircuit {
    RataCircuitNode nodes[CTRL_CIRC_MAX_NODES];
    int32_t in_node;      /* Driven by ideal test source Vin(s) = 1 V wrt GND (node 0) */
    int32_t out_node;     /* Probed output Vout(s) wrt GND -> G(s) = Vout(s) / Vin(s) */
    RataCircuitComp comps[CTRL_CIRC_MAX_COMPS];
    size_t comp_count;
} RataCtrlCircuit;

/* Parses engineering SI values such as "10k", "4.7u", "100n", "22m", "1.5M", "50" into `*out`. */
RataStatus ctrl_parse_si_value(const char *text, double *out);

const char *ctrl_circuit_preset_name(RataCircuitPreset p);
const char *ctrl_circuit_comp_kind_str(RataCircuitCompKind k);

/* Loads a standard textbook EE control circuit into `circ`. */
void ctrl_circuit_load_preset(RataCtrlCircuit *circ, RataCircuitPreset preset);

/* Adds a node or component to `circ` (returns index >= 0 on success, -1 if full/invalid). */
int32_t ctrl_circuit_add_node(RataCtrlCircuit *circ, const char *label, float x, float y);
int32_t ctrl_circuit_add_comp(RataCtrlCircuit *circ,
                              RataCircuitCompKind kind,
                              int32_t na,
                              int32_t nb,
                              int32_t nc,
                              const char *val_str);
void ctrl_circuit_remove_comp(RataCtrlCircuit *circ, size_t comp_idx);
void ctrl_circuit_remove_node(RataCtrlCircuit *circ, int32_t node_idx);

/* Solves `circ` via exact s-domain Modified Nodal Analysis (G + s*E)*X(s) = B
 * over rational polynomials to obtain minimal G(s) = Vout(s) / Vin(s). */
RataStatus ctrl_circuit_solve_tf(const RataCtrlCircuit *circ,
                                 RataCtrlTf *tf_out,
                                 RataCalcSheet *sheet_out,
                                 char *err_buf,
                                 size_t err_cap,
                                 RataArena *scratch);

#endif /* RATA_ENGINES_CTRL_CIRCUIT_H */
