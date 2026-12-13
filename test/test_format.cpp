#include "../src/CpqCore.h"
#include <iostream>
#include <fstream>
#include <sstream>
int main(int c,char**v){std::ifstream f(v[1]);std::stringstream ss;ss<<f.rdbuf();std::string s=ss.str();
 try{ std::string o=cpq::format(s); std::cout<<o<<"\n";
  std::cout<<"ROUNDTRIP "<<(cpq::compact(o)==cpq::compact(s)?"OK":"MISMATCH")<<"\n";
  std::cout<<"IDEMPOTENT "<<(cpq::format(o)==o?"OK":"NO")<<"\n";
 }catch(cpq::ParseError&e){std::cout<<"ERR at "<<e.pos<<": "<<e.what()<<"\n";}}
