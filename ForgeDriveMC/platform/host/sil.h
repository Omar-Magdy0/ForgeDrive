#ifndef SIL_H
#define SIL_H
#include <math.h>
#include <stdio.h>
/**
 * Equations aid @   https://colab.research.google.com/drive/1znA4MlEywY9Z5h4IoQfeT-dujAUs9yPJ?usp=sharing
 */
// #define EIGEN_SOLVER
#if defined(EIGEN_SOLVER)
#include <Eigen/Dense>
#endif
struct DummyLoad {
  double Tc = 0.1;
  double B  = 2.5e-4;
  double K  = 1e-7;
  double J  = 0.025;
};
struct Sil {
  struct State {
    double       time;
    double       ip[3]; /** Phase currents ia, ib, ic */
    double       vp[3]; /** Motor terminal voltages va, vb, vc */
    double       vp_filt[3];
    double       vn;
    double       vn_filt;
    double       vinv[3];          /** inverter equivelant average voltage source */
    double       rinv[3];          /** inverter equivelant average impedance */
    double       Lself[3];         /** Laa, Lbb, Lcc*/
    double       Lmut[3];          /** Lab, Lbc, Lca*/
    double       dPsim_dTheta[3];  /** Rate of change of field flux with respect to angle*/
    double       dLself_dTheta[3]; /** Rate of change of self inductances with respect to angle*/
    double       dLmut_dTheta[3];  /** Rate of change of mutual inductances with respect to angle*/
    double       dPsim_dt[3];
    double       theta;            /** Rotor mechanical angle radians */
    double       omega;            /** Rotor mechanical angular speed radians per second */
    double       alignment_torque; /** Motor alignment torque_sp */
    double       drive_n1[3];
    double       reluctance_torque; /** Motor reluctance torque_sp */
    double       torque_sp;         /** Motor total developed torque_sp */
    unsigned int steps_after_discontinuity = 0;
  } state;
  struct Param {
    double motor_Rs;          /** stator resistance */
    double motor_Ls;          /** stator inductance */
    double motor_Lm;          /** magnetizing inductance */
    double motor_Ms;          /** mutual inductance */
    double motor_fluxLinkage; /** flux linkage */
    double motor_pp;          /** pole pairs */
    double motor_rotorOffset; /** rotor offset rads*/
    double motor_J;           /** motor inertia */
    double motor_B;           /** motor damping coofficient */
    double inv_Ron;           /** inverter on resistance */
    double inv_Roff;
    double inv_alpha      = 0; /** inverter impedance transition constant in terms of samples*/
    double inv_deatime_ns = 1000;
    double inv_pwm_freq;
    double load_J;
    double load_B;
    double filt_cuttoff = 400;
    void (*dPsim_dTheta)(double theta_e, double dPsi_dTheta[3]);
    unsigned int discontinuity_substep = 20;
    unsigned int discontinuity_forward = 10;
  } param;
  struct Input {
    double dt;
    double duty[3];  /** inverter duty cycles for a,b,c */
    double drive[3]; /** inverter drive for a,b,c  1 for driven, 0 for float/Hi-Z */
    double vcc;      /** inverter supply voltage */
    double load_torque;
  };
  static inline double trapezoidal_wave(double theta) {
    static const double angles[] = {0, M_PI / 6, 5 * M_PI / 6, M_PI, 7 * M_PI / 6, 11 * M_PI / 6, 12 * M_PI / 6};
    static const double values[] = {0, 1, 1, 0, -1, -1, 0};
    theta                        = fmod(theta, 2 * M_PI);
    if (theta < 0) theta += 2 * M_PI;
    int cval_idx, nval_idx = 0;
    int arr_size = sizeof(angles) / sizeof(double);
    for (int i = 0; i < arr_size; i++) {
      if (theta >= angles[i]) { cval_idx = i; }
    }
    nval_idx = (cval_idx + 1) % arr_size;
    double m = (values[nval_idx] - values[cval_idx]) / (angles[nval_idx] - angles[cval_idx]);
    return values[cval_idx] + m * (theta - angles[cval_idx]);
  }
  class {
    FILE* file;
  public:
    bool start(const char* filename) {
      file = fopen(filename, "w");
      if (file) {
        fprintf(file,
                "Time,theta,omega,torque_sp,alignment_torque,reluctance_torque,ip_a,ip_b,ip_c,vp_a,vp_b,vp_c,vn,vinv_a,vinv_b,vinv_c,rinv_a,rinv_b,rinv_c\n");
        return true;
      } else {
        return false;
      }
    }
    bool log(const State& s) {
      if (file) {
        fprintf(file,
                "%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,"
                "%.9f,%.9f,%.9f,"
                "%.9f,%.9f,%.9f,%.9f,"
                "%.9f,%.9f,%.9f,"
                "%.9f,%.9f,%.9f\n",
                s.time, s.theta, s.omega, s.torque_sp, s.alignment_torque, s.reluctance_torque, s.ip[0], s.ip[1], s.ip[2], s.vp[0], s.vp[1], s.vp[2], s.vn,
                s.vinv[0], s.vinv[1], s.vinv[2], s.rinv[0], s.rinv[1], s.rinv[2]);
        return true;
      }
      return false;
    }
    bool stop() {
      if (file) {
        fclose(file);
        file = nullptr;
        return true;
      } else {
        return false;
      }
    }
  } logger;
  void step(const Input& in) {
    state.time += in.dt;
    // Inverter equivelance
    // Motor equivelant circuit update
    constexpr double m_2pi3          = 2 * M_PI / 3;
    constexpr double m_pi6           = M_PI / 6;
    double           theta_e         = param.motor_pp * state.theta + param.motor_rotorOffset;
    double           omega_e         = param.motor_pp * state.omega;
    double           phase_angles[3] = {theta_e, theta_e - m_2pi3, theta_e + m_2pi3};
    param.dPsim_dTheta(theta_e, state.dPsim_dTheta);
    for (int i = 0; i < 3; i++) {
      state.Lself[i]         = param.motor_Ls + param.motor_Lm * cos(2 * phase_angles[i]);
      state.dLself_dTheta[i] = -2 * param.motor_Lm * sin(2 * phase_angles[i]);
      state.Lmut[i]          = -param.motor_Ms - param.motor_Lm * cos(2 * (phase_angles[i] + m_pi6));
      state.dLmut_dTheta[i]  = 2 * param.motor_Lm * sin(2 * (phase_angles[i] + m_pi6));
      state.dPsim_dt[i]      = state.dPsim_dTheta[i] * omega_e;
    }
    // Circuit solver
    // Solving for the following Set of Equations for motor phase voltages vp_a, vp_b, vp_c
    // Vpn = R*I + dPsi/dt
    // dPsi/dt = dPsim/dTheta * dTheta/dt + dL/dt * I + L * dI/dt
    // L is inductance matrix with Lself on diagonal and Lmut on off diagonal
    // treating dL/dt as a resistance term
    // A = B*X + C*dX/dt
    // using backward euler for dX/dt = (X - Xprev)/dt
    // A - C/dt*Xprev = (B + C/dt)*X
    // E = G*X
    //
#ifndef EIGEN_SOLVER
    // Circuit solver
    int substep = 1;
    for (int i = 0; i < 3; i++) {
      if (in.drive[i] != state.drive_n1[i]) {
        // discontinuity detection
        state.steps_after_discontinuity = param.discontinuity_forward;
        break;
      }
    }
    if (state.steps_after_discontinuity > 0) {
      // substep for n base steps after discontinuity
      substep = param.discontinuity_substep;
      state.steps_after_discontinuity--;
    }
    double dt = in.dt / substep;
    for (int i = 0; i < substep; i++) {
      inverter_step(in, dt);
      electrical_solve(in, dt, theta_e, omega_e);
    }
    double filt_alpha = 2 * M_PI * param.filt_cuttoff * in.dt;
    for (int i = 0; i < 3; i++) state.vp_filt[i] = state.vp_filt[i] + filt_alpha * (state.vp[i] - state.vp_filt[i]);
    state.vn_filt = state.vn_filt + filt_alpha * (state.vn - state.vn_filt);
    // Keep the drive variable (main source of discontinuity for discontinuity detection)
    for (int i = 0; i < 3; i++) state.drive_n1[i] = in.drive[i];
    // Electromechanical conversion
    state.alignment_torque = param.motor_pp * (state.ip[0] * state.dPsim_dTheta[0] + state.ip[1] * state.dPsim_dTheta[1] + state.ip[2] * state.dPsim_dTheta[2]);
    state.reluctance_torque  = state.ip[0] * (state.dLself_dTheta[0] * state.ip[0] + state.dLmut_dTheta[0] * state.ip[1] + state.dLmut_dTheta[2] * state.ip[2]);
    state.reluctance_torque += state.ip[1] * (state.dLmut_dTheta[0] * state.ip[0] + state.dLself_dTheta[1] * state.ip[1] + state.dLmut_dTheta[1] * state.ip[2]);
    state.reluctance_torque += state.ip[2] * (state.dLmut_dTheta[2] * state.ip[0] + state.dLmut_dTheta[1] * state.ip[1] + state.dLself_dTheta[2] * state.ip[2]);
    state.reluctance_torque  = 0.5 * param.motor_pp * state.reluctance_torque;
    state.torque_sp          = state.alignment_torque + state.reluctance_torque;
// Eigen Based implementation
#else
    Eigen::Matrix<double, 4, 4> B;
    for (int i = 0; i < 3; i++) {
      B(i, i) = state.rinv[i] + param.motor_Rs + state.dLself_dTheta[i] * omega_e;
      B(i, 3) = 1;
      B(3, i) = 1;
    }
    B(0, 1) = state.dLmut_dTheta[0] * omega_e;
    B(1, 0) = state.dLmut_dTheta[0] * omega_e;
    B(0, 2) = state.dLmut_dTheta[2] * omega_e;
    B(2, 0) = state.dLmut_dTheta[2] * omega_e;
    B(1, 2) = state.dLmut_dTheta[1] * omega_e;
    B(2, 1) = state.dLmut_dTheta[1] * omega_e;
    B(3, 3) = 0;
    Eigen::Matrix<double, 4, 4> C_dt;
    for (int i = 0; i < 3; i++) {
      C_dt(i, i) = state.Lself[i];
      C_dt(i, 3) = 0;
      C_dt(3, i) = 0;
    }
    C_dt(0, 1) = state.Lmut[0];
    C_dt(1, 0) = state.Lmut[0];
    C_dt(0, 2) = state.Lmut[2];
    C_dt(2, 0) = state.Lmut[2];
    C_dt(1, 2) = state.Lmut[1];
    C_dt(2, 1) = state.Lmut[1];
    C_dt(3, 3) = 0;
    C_dt       = C_dt / in.dt;
    Eigen::Matrix<double, 4, 1> A;
    for (int i = 0; i < 3; i++) A(i, 0) = state.vinv[i] - dPsim_dt[i];
    A(3, 0) = 0;
    Eigen::Matrix<double, 4, 1> X;
    Eigen::Matrix<double, 4, 1> X_prev;
    X_prev << state.ip[0], state.ip[1], state.ip[2], state.vn;
    Eigen::Matrix<double, 4, 1> lhs = A - C_dt * X_prev;
    Eigen::Matrix<double, 4, 4> rhs = B + C_dt;
    // LU Decomposition
    X = rhs.inverse() * lhs;
    // Extract results
    state.ip[0] = X(0);
    state.ip[1] = X(1);
    state.ip[2] = X(2);
    state.vn    = X(3);
    for (int i = 0; i < 3; i++) state.vp[i] = state.vinv[i] - state.ip[i] * state.rinv[i];
    state.alignment_torque = param.motor_pp * (state.ip[0] * state.dPsim_dTheta[0] + state.ip[1] * state.dPsim_dTheta[1] + state.ip[2] * state.dPsim_dTheta[2]);
    state
        .reluctance_torque = param.motor_pp * 0.5 *
                             (state.ip[0] * (state.dLself_dTheta[0] * state.ip[0] + state.dLmut_dTheta[0] * state.ip[1] + state.dLmut_dTheta[2] * state.ip[2]) +
                              state.ip[1] * (state.dLmut_dTheta[0] * state.ip[0] + state.dLself_dTheta[1] * state.ip[1] + state.dLmut_dTheta[1] * state.ip[2]) +
                              state.ip[2] * (state.dLmut_dTheta[2] * state.ip[0] + state.dLmut_dTheta[1] * state.ip[1] + state.dLself_dTheta[2] * state.ip[2]));
    state.torque_sp        = state.alignment_torque + state.reluctance_torque;
#endif
    // Mechanical solve backward euler
    double J_dt = (param.motor_J + param.load_J) / in.dt;
    double Bt   = param.motor_B + param.load_B;
    double T    = state.torque_sp - in.load_torque;
    state.omega = (T + J_dt * state.omega) / (J_dt + Bt);
    state.theta = state.omega * in.dt + state.theta;
  }
  void electrical_solve(const Sil::Input& in, double dt, double theta_e, double omega_e) {
    double Rself[3], Rmut[3];
    for (int i = 0; i < 3; i++) {
      Rself[i] = state.rinv[i] + param.motor_Rs + state.dLself_dTheta[i] * omega_e;
      Rmut[i]  = state.dLmut_dTheta[i] * omega_e;
    }
    // Backward euler equivelant solving
    //  Set of equations
    //
    double L_dt[2][2];
    L_dt[0][0] = (state.Lself[0] + state.Lself[2] - 2 * state.Lmut[2]) / dt;
    L_dt[0][1] = (state.Lmut[0] - state.Lmut[1] - state.Lmut[2] + state.Lself[2]) / dt;
    L_dt[1][0] = (state.Lmut[0] - state.Lmut[1] - state.Lmut[2] + state.Lself[2]) / dt;
    L_dt[1][1] = (state.Lself[1] + state.Lself[2] - 2 * state.Lmut[1]) / dt;
    double E[2];
    E[0] = (state.vinv[0] - state.dPsim_dt[0]) - (state.vinv[2] - state.dPsim_dt[2]) + L_dt[0][0] * state.ip[0] + L_dt[0][1] * state.ip[1];
    E[1] = (state.vinv[1] - state.dPsim_dt[1]) - (state.vinv[2] - state.dPsim_dt[2]) + L_dt[1][0] * state.ip[0] + L_dt[1][1] * state.ip[1];
    double R[2][2];
    R[0][0]         = Rself[0] + Rself[2] - 2 * Rmut[2] + L_dt[0][0];
    R[0][1]         = Rmut[0] - Rmut[1] - Rmut[2] + Rself[2] + L_dt[0][1];
    R[1][0]         = Rmut[0] - Rmut[1] - Rmut[2] + Rself[2] + L_dt[1][0];
    R[1][1]         = Rself[1] - 2 * Rmut[1] + Rself[2] + L_dt[1][1];
    double iprev[3] = {state.ip[0], state.ip[1], state.ip[2]};
    // Solve 2x2 system through inverting R
    double det = R[0][0] * R[1][1] - R[1][0] * R[0][1];
    // lets solve for ip[0] and ip[1]
    state.ip[0] = (E[0] * R[1][1] - E[1] * R[0][1]) / det;
    state.ip[1] = (E[1] * R[0][0] - E[0] * R[1][0]) / det;
    state.ip[2] = -state.ip[0] - state.ip[1];
    // Now 3 phase abc currents ready....  get Phase voltages on motor terminals
    for (int i = 0; i < 3; i++) state.vp[i] = state.vinv[i] - state.ip[i] * state.rinv[i];
    state.vn  = ((state.vinv[2] - state.dPsim_dt[2]) + (state.Lmut[2] / dt) * iprev[0] + (state.Lmut[1] / dt) * iprev[1] + (state.Lself[2] / dt) * iprev[2]);
    state.vn -= ((Rmut[2] + state.Lmut[2] / dt) * state.ip[0] + (Rmut[1] + state.Lmut[1] / dt) * state.ip[1] + (Rself[2] + state.Lself[2] / dt) * state.ip[2]);
  }
  void inverter_step(const Sil::Input& in, double dt) {
    for (int i = 0; i < 3; i++) {
      if (in.drive[i]) {
        double dtv    = (in.vcc * ((double)param.inv_deatime_ns * param.inv_pwm_freq) / 1e9) * ((state.ip[i] > 0.05) ? -1 : (state.ip[i] < -0.05) ? 1 : 0);
        state.vinv[i] = (in.vcc * in.duty[i]) * in.drive[i] + dtv;
        state.rinv[i] = param.inv_Ron;
      } else {
        if (state.ip[i] > 0.2) {
          state.vinv[i] = -0.7;
          state.rinv[i] = param.inv_Ron;
        } else if (state.ip[i] < -0.2) {
          state.vinv[i] = in.vcc + 0.7;
          state.rinv[i] = param.inv_Ron;
        } else {
          state.vinv[i] = in.vcc * 0.5;
          state.rinv[i] = param.inv_Roff;
        }
      }
    }
  }
  void abc_to_dq(float a, float b, float c, float* d, float* q) {
    // Clarke transform (abc -> αβ)
    float alpha = (2.0f / 3.0f) * (a - 0.5f * b - 0.5f * c);
    float beta  = (2.0f / 3.0f) * (0.86602540378f * b - 0.86602540378f * c); // sqrt(3)/2
    // Park transform (αβ -> dq)
    float theta_e = param.motor_pp * state.theta + param.motor_rotorOffset;
    // Park transform (αβ -> dq)
    *d = alpha * cosf(theta_e) + beta * sinf(theta_e);
    *q = -alpha * sinf(theta_e) + beta * cosf(theta_e);
  }
  void abc_to_alpha_beta(float a, float b, float c, float* alpha, float* beta) {
    // Clarke transform (abc -> αβ)
    *alpha = (2.0f / 3.0f) * (a - 0.5f * b - 0.5f * c);
    *beta  = (2.0f / 3.0f) * (0.86602540378f * b - 0.86602540378f * c); // sqrt(3)/2
  }
};
inline Sil        sil;
inline Sil::Input sil_input;
inline DummyLoad  dummy_load;
#endif // SIL_H
